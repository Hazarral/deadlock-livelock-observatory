//clock_gettime and CLOCK_MONOTONIC are POSIX, and CMAKE_C_EXTENSIONS is OFF
#define _POSIX_C_SOURCE 200809L
#include "resource_manager.h"
#include "constants.h"
#include "obs_log.h"

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

//The caller must hold rm->lock
static Resource* find_resource(const ResourceManager* rm, int resource_id) {
    for (size_t i = 0; i < rm->count; i++) {
        if (rm->resources[i]->resource_id == resource_id) {
            return rm->resources[i];
        }
    }
    return NULL;
}

//The caller must hold rm->lock
static int grow_if_full(ResourceManager* rm) {
    if (rm->count < rm->capacity) {
        return 0;
    }

    //Guard against overflow when doubling
    if (rm->capacity > SIZE_MAX / 2 / sizeof(Resource*)) {
        return ENOMEM;
    }

    size_t new_capacity = rm->capacity * 2;
    Resource** new_buffer = realloc(rm->resources, new_capacity * sizeof(Resource*));

    //On failure the old buffer is still valid and untouched
    if (new_buffer == NULL) {
        return ENOMEM;
    }

    rm->resources = new_buffer;
    rm->capacity = new_capacity;
    return 0;
}

//---- Starvation and aging (Lecture 5), the caller must hold rm->lock ----

static long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

//A request counts only while the thread keeps asking. A thread that gave up or ended
//stops asking, and after RM_REQUEST_STALE_MS its request no longer counts
static bool request_is_live(const ResourceManager* rm, int thread_id, long now) {
    return rm->want[thread_id] >= 0 && now - rm->want_seen_ms[thread_id] <= RM_REQUEST_STALE_MS;
}

static void remember_request(ResourceManager* rm, int thread_id, int resource_id, long now) {
    if (rm->want[thread_id] != resource_id || !request_is_live(rm, thread_id, now)) {
        rm->want[thread_id] = resource_id;
        rm->want_since_ms[thread_id] = now;
        rm->bypassed[thread_id] = 0;
    }
    rm->want_seen_ms[thread_id] = now;
    rm->tracking = true;
}

//Did `other` ask for the resource before `thread_id`? A thread that has not asked yet comes
//after everyone who is already asking, even when both happened in the same millisecond
static bool asked_earlier(const ResourceManager* rm, int other, int thread_id, int resource_id, long now) {
    if (other == thread_id || rm->want[other] != resource_id || !request_is_live(rm, other, now)) {
        return false;
    }
    bool i_am_asking = rm->want[thread_id] == resource_id && request_is_live(rm, thread_id, now);
    return !i_am_asking || rm->want_since_ms[other] < rm->want_since_ms[thread_id];
}

//Aging: is another thread still asking for this resource, and has it waited longer?
//With equal base priorities, the longest wait means the highest aged priority
static bool older_request_waiting(const ResourceManager* rm, int resource_id, int thread_id, long now) {
    for (int other = 0; other < MAX_THREADS; other++) {
        if (asked_earlier(rm, other, thread_id, resource_id, now)) {
            return true;
        }
    }
    return false;
}

//The thread was just granted the resource: everyone who asked for it earlier was passed over
static void note_grant(ResourceManager* rm, int resource_id, int thread_id) {
    if (!rm->tracking || thread_id < 0 || thread_id >= MAX_THREADS) {
        return; //no request was ever remembered, nothing to count
    }
    long now = now_ms();
    for (int other = 0; other < MAX_THREADS; other++) {
        if (asked_earlier(rm, other, thread_id, resource_id, now)) {
            rm->bypassed[other]++;
        }
    }
    rm->want[thread_id] = -1;
    rm->bypassed[thread_id] = 0;
}

//Shared policy helpers
//These implement the parts every policy has in common, so each policy only
//contains its own decision logic.

//The caller must hold rm->lock
static bool thread_holds_any(const ResourceManager* rm, int thread_id) {
    for (size_t i = 0; i < rm->count; i++) {
        if (rm->resources[i]->owner_thread_id == thread_id) {
            return true;
        }
    }
    return false;
}

//The caller must hold rm->lock
//Returns true and stores the highest resource id the thread owns in *highest_id
static bool highest_held_resource_id(const ResourceManager* rm, int thread_id, int* highest_id) {
    bool found = false;

    for (size_t i = 0; i < rm->count; i++) {
        if (rm->resources[i]->owner_thread_id != thread_id) {
            continue;
        }

        if (!found || rm->resources[i]->resource_id > *highest_id) {
            *highest_id = rm->resources[i]->resource_id;
            found = true;
        }
    }

    return found;
}

//The caller must hold rm->lock
//Tries to take the resource without blocking. On success the resource mutex
//is locked and its owner is recorded; rm->lock is still held by the caller.
static int try_acquire_locked(Resource* resource, int thread_id) {
    if (pthread_mutex_trylock(&resource->mutex) != 0) {
        return EBUSY;
    }

    resource->owner_thread_id = thread_id;
    return 0;
}

//The caller must hold rm->lock
//Takes a resource without waiting and always releases rm->lock.
//retried: the caller will repeat the request on EBUSY (bounded retry). Only then the request
//is remembered for starvation counting and, with aging on, an older request goes first
static int acquire_nowait(ResourceManager* rm, Resource* resource, int thread_id, bool retried) {
    int err;
    long now = retried ? now_ms() : 0;

    if (retried && rm->aging && older_request_waiting(rm, resource->resource_id, thread_id, now)) {
        err = EBUSY; //aging: a thread that has waited longer is served first
    } else {
        err = try_acquire_locked(resource, thread_id);
    }

    if (err == 0) {
        note_grant(rm, resource->resource_id, thread_id);
    } else if (retried) {
        remember_request(rm, thread_id, resource->resource_id, now);
    }
    pthread_mutex_unlock(&rm->lock);

    if (err != 0) {
        return err;
    }

    if (rm->wfg != NULL) {
        return wfg_clear(rm->wfg, thread_id);
    }
    return 0;
}

//The caller must hold rm->lock
static bool is_cancelled_locked(const ResourceManager* rm, int thread_id) {
    return thread_id >= 0 && thread_id < MAX_THREADS && rm->cancelled[thread_id];
}

//The caller must hold rm->lock
//Points the waiter's edge at whoever owns the resource now. waiting_on is the owner the
//edge currently points at, UNINITIALIZED_OWNER_ID when there is no edge
static int update_wait_edge(ResourceManager* rm, const Resource* resource, int thread_id,
                            int* waiting_on) {
    int owner = resource->owner_thread_id;
    if (owner == thread_id) {
        owner = UNINITIALIZED_OWNER_ID;
    }
    if (rm->wfg == NULL || owner == *waiting_on) {
        return 0;
    }

    int err = 0;
    if (*waiting_on != UNINITIALIZED_OWNER_ID) {
        err = wfg_clear(rm->wfg, thread_id);
        *waiting_on = UNINITIALIZED_OWNER_ID;
    }
    if (err == 0 && owner != UNINITIALIZED_OWNER_ID) {
        err = wfg_add_dependency(rm->wfg, thread_id, owner);
        if (err == 0) {
            *waiting_on = owner;
        }
    }
    return err;
}

//The caller must hold rm->lock
//Waits for a resource, releasing rm->lock while blocked.
//The wait is cut into slices, so that rm_cancel can end it
static int acquire_wait(ResourceManager* rm, Resource* resource, int thread_id) {
    int waiting_on = UNINITIALIZED_OWNER_ID;
    int err;

    for (;;) {
        if (is_cancelled_locked(rm, thread_id)) {
            err = ECANCELED;
            break;
        }

        //Record who this thread is about to wait for, before blocking
        //The owner may change while blocked, the next slice corrects the edge
        err = update_wait_edge(rm, resource, thread_id, &waiting_on);
        if (err != 0) {
            break;
        }

        //Never block while holding the manager lock, or one waiting thread would freeze the whole manager
        //Resources are only destroyed in rm_destroy, so the pointer stays valid
        pthread_mutex_unlock(&rm->lock);
        err = lock_timed(resource, RM_WAIT_SLICE_MS);
        pthread_mutex_lock(&rm->lock);

        if (err == ETIMEDOUT) {
            continue;
        }

        //Cancelled while the resource was becoming free: give it straight back
        if (err == 0 && is_cancelled_locked(rm, thread_id)) {
            unlock(resource);
            err = ECANCELED;
        }
        break;
    }

    if (err == 0) {
        resource->owner_thread_id = thread_id;
        note_grant(rm, resource->resource_id, thread_id);
    }
    pthread_mutex_unlock(&rm->lock);

    //We are no longer waiting for anyone
    if (rm->wfg != NULL) {
        int clear_err = wfg_clear(rm->wfg, thread_id);
        if (err == 0) {
            err = clear_err;
        }
    }
    return err;
}

//Release is the same for every policy: only the owner may release, and the
//owner is cleared before the mutex is unlocked.
static int common_release(ResourceManager* rm, int thread_id, int resource_id) {
    int err = pthread_mutex_lock(&rm->lock);
    if (err != 0) {
        return err;
    }

    Resource* resource = find_resource(rm, resource_id);
    if (resource == NULL) {
        pthread_mutex_unlock(&rm->lock);
        return ENOENT;
    }

    if (resource->owner_thread_id != thread_id) {
        pthread_mutex_unlock(&rm->lock);
        return EPERM;
    }

    //Clear the owner first, so nobody can see a free mutex that still claims an owner
    resource->owner_thread_id = UNINITIALIZED_OWNER_ID;
    pthread_mutex_unlock(&rm->lock);

    return unlock(resource);
}

//Blocking policy

static int blocking_request(ResourceManager* rm, int thread_id, int resource_id) {
    int err = pthread_mutex_lock(&rm->lock);
    if (err != 0) {
        return err;
    }

    Resource* resource = find_resource(rm, resource_id);
    if (resource == NULL) {
        pthread_mutex_unlock(&rm->lock);
        return ENOENT;
    }

    //A thread cannot acquire what it already owns; a non-recursive mutex would deadlock
    if (resource->owner_thread_id == thread_id) {
        pthread_mutex_unlock(&rm->lock);
        return EDEADLK;
    }

    return acquire_wait(rm, resource, thread_id);
}

//Prevention policy: eliminate the "hold and wait" Coffman condition.
//A thread that holds nothing may wait normally; a thread that already holds
//a resource may only take one that is free right now, so it never waits
//while holding something.
static int prevention_request(ResourceManager* rm, int thread_id, int resource_id) {
    if (thread_id < 0 || thread_id >= MAX_THREADS) {
        return EINVAL;
    }

    int err = pthread_mutex_lock(&rm->lock);
    if (err != 0) {
        return err;
    }

    Resource* resource = find_resource(rm, resource_id);
    if (resource == NULL) {
        pthread_mutex_unlock(&rm->lock);
        return ENOENT;
    }

    if (resource->owner_thread_id == thread_id) {
        pthread_mutex_unlock(&rm->lock);
        return EDEADLK;
    }

    if (thread_holds_any(rm, thread_id)) {
        //Never wait while holding a resource: take it now or give up
        return acquire_nowait(rm, resource, thread_id, false);
    }

    return acquire_wait(rm, resource, thread_id);
}

static bool banker_max_claim(int thread_id, size_t resource_index) {
    (void)thread_id;
    (void)resource_index;
    return true;
}

static bool banker_state_is_safe(const ResourceManager* rm,
                                 const bool allocation[MAX_THREADS][MAX_RESOURCES],
                                 const bool available[MAX_RESOURCES]) {
    const size_t n = rm->count;

    bool work[MAX_RESOURCES];
    bool finish[MAX_THREADS];

    for (size_t r = 0; r < n; r++) {
        work[r] = available[r];
    }

    for (int t = 0; t < MAX_THREADS; t++) {
        bool holds = false;
        for (size_t r = 0; r < n; r++) {
            if (allocation[t][r]) {
                holds = true;
                break;
            }
        }
        finish[t] = !holds;
    }

    bool changed = true;
    while (changed) {
        changed = false;

        for (int t = 0; t < MAX_THREADS; t++) {
            if (finish[t]) {
                continue;
            }

            bool can_finish = true;
            for (size_t r = 0; r < n; r++) {
                bool need = banker_max_claim(t, r) && !allocation[t][r];
                if (need && !work[r]) {
                    can_finish = false;
                    break;
                }
            }
            if (!can_finish) {
                continue;
            }

            for (size_t r = 0; r < n; r++) {
                if (allocation[t][r]) {
                    work[r] = true;
                }
            }
            finish[t] = true;
            changed = true;
        }
    }

    for (int t = 0; t < MAX_THREADS; t++) {
        if (!finish[t]) {
            return false;
        }
    }
    return true;
}

static int avoidance_request(ResourceManager* rm, int thread_id, int resource_id) {
    if (thread_id < 0 || thread_id >= MAX_THREADS) {
        return EINVAL;
    }

    int err = pthread_mutex_lock(&rm->lock);
    if (err != 0) {
        return err;
    }

    Resource* resource = find_resource(rm, resource_id);
    if (resource == NULL) {
        pthread_mutex_unlock(&rm->lock);
        return ENOENT;
    }

    if (rm->count > MAX_RESOURCES) {
        pthread_mutex_unlock(&rm->lock);
        return E2BIG;
    }

    if (resource->owner_thread_id == thread_id) {
        pthread_mutex_unlock(&rm->lock);
        return EDEADLK;
    }

    size_t requested = 0;
    while (requested < rm->count && rm->resources[requested] != resource) {
        requested++;
    }

    bool allocation[MAX_THREADS][MAX_RESOURCES] = {{ false }};
    bool available[MAX_RESOURCES] = { false };

    for (size_t r = 0; r < rm->count; r++) {
        int owner = rm->resources[r]->owner_thread_id;
        if (owner == UNINITIALIZED_OWNER_ID) {
            available[r] = true;
        } else if (owner >= 0 && owner < MAX_THREADS) {
            allocation[owner][r] = true;
        }
    }

    if (!available[requested]) {
        pthread_mutex_unlock(&rm->lock);
        obs_log_banker(thread_id, resource_id, -1, EAGAIN);
        return EAGAIN;
    }

    allocation[thread_id][requested] = true;
    available[requested] = false;

    if (!banker_state_is_safe(rm, allocation, available)) {
        pthread_mutex_unlock(&rm->lock);
        obs_log_banker(thread_id, resource_id, 0, EAGAIN);
        return EAGAIN;
    }

    err = acquire_nowait(rm, resource, thread_id, false);
    int result = err == EBUSY ? EAGAIN : err;
    obs_log_banker(thread_id, resource_id, 1, result);
    return result;
}

//Ordered blocking policy: remove the circular-wait Coffman condition.
//A thread must request resources in strictly increasing resource_id order.
//Because no cycle can be formed in the wait-for graph, deadlock is impossible.
static int ordered_request(ResourceManager* rm, int thread_id, int resource_id) {
    if (thread_id < 0 || thread_id >= MAX_THREADS) {
        return EINVAL;
    }

    int err = pthread_mutex_lock(&rm->lock);
    if (err != 0) {
        return err;
    }

    Resource* resource = find_resource(rm, resource_id);
    if (resource == NULL) {
        pthread_mutex_unlock(&rm->lock);
        return ENOENT;
    }

    if (resource->owner_thread_id == thread_id) {
        pthread_mutex_unlock(&rm->lock);
        return EDEADLK;
    }

    int highest_id = 0;
    if (highest_held_resource_id(rm, thread_id, &highest_id) &&
        resource->resource_id <= highest_id) {
        //Going backwards would allow a cycle, refuse instead of blocking
        pthread_mutex_unlock(&rm->lock);
        return EDEADLK;
    }

    return acquire_wait(rm, resource, thread_id);
}

//Non-blocking policy: one trylock, EBUSY immediately when the resource is busy.
//The bounded retry policy composes with this by letting the worker repeat the
//same request up to its retry_limit.
static int nonblocking_request(ResourceManager* rm, int thread_id, int resource_id) {
    if (thread_id < 0 || thread_id >= MAX_THREADS) {
        return EINVAL;
    }

    int err = pthread_mutex_lock(&rm->lock);
    if (err != 0) {
        return err;
    }

    Resource* resource = find_resource(rm, resource_id);
    if (resource == NULL) {
        pthread_mutex_unlock(&rm->lock);
        return ENOENT;
    }

    if (resource->owner_thread_id == thread_id) {
        pthread_mutex_unlock(&rm->lock);
        return EDEADLK;
    }

    //Bounded retry repeats this request, so it is remembered (starvation, aging)
    return acquire_nowait(rm, resource, thread_id, rm->policy->retry_limit > 0);
}

const AllocationPolicy rm_blocking_policy = {
    blocking_request,
    common_release,
    0
};

const AllocationPolicy rm_prevention_policy = {
    prevention_request,
    common_release,
    0
};

const AllocationPolicy rm_avoidance_policy = {
    avoidance_request,
    common_release,
    RM_BOUNDED_RETRY_LIMIT
};

const AllocationPolicy rm_nonblocking_policy = {
    nonblocking_request,
    common_release,
    0
};

const AllocationPolicy rm_bounded_retry_policy = {
    nonblocking_request,
    common_release,
    RM_BOUNDED_RETRY_LIMIT
};

const AllocationPolicy rm_ordered_policy = {
    ordered_request,
    common_release,
    0
};

//Manager

ResourceManager* rm_create(size_t initial_capacity, const AllocationPolicy* policy, WaitForGraph* wfg) {
    if (initial_capacity == 0) {
        initial_capacity = RM_DEFAULT_CAPACITY;
    }
    if (initial_capacity > SIZE_MAX / sizeof(Resource*)) {
        return NULL;
    }

    ResourceManager* rm = malloc(sizeof(ResourceManager));
    if (rm == NULL) {
        return NULL;
    }

    rm->resources = malloc(initial_capacity * sizeof(Resource*));
    if (rm->resources == NULL) {
        free(rm);
        return NULL;
    }

    if (pthread_mutex_init(&rm->lock, NULL) != 0) {
        free(rm->resources);
        free(rm);
        return NULL;
    }

    rm->count = 0;
    rm->capacity = initial_capacity;
    rm->policy = (policy != NULL) ? policy : &rm_blocking_policy;
    rm->wfg = wfg;
    memset(rm->cancelled, 0, sizeof(rm->cancelled));

    rm->tracking = false;
    rm->aging = false;
    for (int t = 0; t < MAX_THREADS; t++) {
        rm->want[t] = -1;
        rm->want_since_ms[t] = 0;
        rm->want_seen_ms[t] = 0;
        rm->bypassed[t] = 0;
    }

    return rm;
}

int rm_destroy(ResourceManager* rm) {
    if (rm == NULL) {
        return EINVAL;
    }

    //Keep going after a failure, so one busy resource does not leak all the others
    //The first error is reported to the caller
    int first_error = 0;

    for (size_t i = 0; i < rm->count; i++) {
        int err = destroy_resource(rm->resources[i]);
        if (err != 0 && first_error == 0) {
            first_error = err;
        }
    }

    free(rm->resources);
    pthread_mutex_destroy(&rm->lock);
    free(rm);

    return first_error;
}

int rm_add_resource(ResourceManager* rm, int resource_id) {
    if (rm == NULL) {
        return EINVAL;
    }

    int err = pthread_mutex_lock(&rm->lock);
    if (err != 0) {
        return err;
    }

    if (find_resource(rm, resource_id) != NULL) {
        pthread_mutex_unlock(&rm->lock);
        return EEXIST;
    }

    err = grow_if_full(rm);
    if (err != 0) {
        pthread_mutex_unlock(&rm->lock);
        return err;
    }

    Resource* resource = create_resource(resource_id);
    if (resource == NULL) {
        pthread_mutex_unlock(&rm->lock);
        return ENOMEM;
    }

    rm->resources[rm->count] = resource;
    rm->count++;

    return pthread_mutex_unlock(&rm->lock);
}

int rm_acquire(ResourceManager* rm, int thread_id, int resource_id) {
    if (rm == NULL || thread_id < 0) {
        return EINVAL;
    }

    //Read the policy under the lock, but call it without the lock because the policy locks by itself
    int err = pthread_mutex_lock(&rm->lock);
    if (err != 0) {
        return err;
    }
    const AllocationPolicy* policy = rm->policy;
    //A cancelled thread (a recovery victim) gets nothing more, also under a policy that never waits
    bool cancelled = is_cancelled_locked(rm, thread_id);
    pthread_mutex_unlock(&rm->lock);

    int result = cancelled ? ECANCELED : policy->request(rm, thread_id, resource_id);

    if (result != EBUSY) {
        obs_log_acquire(thread_id, resource_id, result);
    }
    
    return result;
}

int rm_release(ResourceManager* rm, int thread_id, int resource_id) {
    if (rm == NULL || thread_id < 0) {
        return EINVAL;
    }

    int err = pthread_mutex_lock(&rm->lock);
    if (err != 0) {
        return err;
    }
    const AllocationPolicy* policy = rm->policy;
    pthread_mutex_unlock(&rm->lock);

    int result = policy->release(rm, thread_id, resource_id);
    obs_log_release(thread_id, resource_id, result);
    return result;
}

int rm_set_policy(ResourceManager* rm, const AllocationPolicy* policy) {
    if (rm == NULL || policy == NULL || policy->request == NULL ||
        policy->release == NULL || policy->retry_limit < 0) {
        return EINVAL;
    }

    int err = pthread_mutex_lock(&rm->lock);
    if (err != 0) {
        return err;
    }
    rm->policy = policy;

    return pthread_mutex_unlock(&rm->lock);
}

int rm_retry_limit(ResourceManager* rm) {
    if (rm == NULL) {
        return 0;
    }

    int err = pthread_mutex_lock(&rm->lock);
    if (err != 0) {
        return 0;
    }

    int limit = rm->policy->retry_limit;
    pthread_mutex_unlock(&rm->lock);
    return limit;
}

int rm_cancel(ResourceManager* rm, int thread_id) {
    if (rm == NULL || thread_id < 0 || thread_id >= MAX_THREADS) {
        return EINVAL;
    }

    int err = pthread_mutex_lock(&rm->lock);
    if (err != 0) {
        return err;
    }
    rm->cancelled[thread_id] = true;

    return pthread_mutex_unlock(&rm->lock);
}

bool rm_is_cancelled(ResourceManager* rm, int thread_id) {
    if (rm == NULL || pthread_mutex_lock(&rm->lock) != 0) {
        return false;
    }

    bool cancelled = is_cancelled_locked(rm, thread_id);
    pthread_mutex_unlock(&rm->lock);
    return cancelled;
}

size_t rm_held_count(ResourceManager* rm, int thread_id) {
    if (rm == NULL || thread_id < 0 || pthread_mutex_lock(&rm->lock) != 0) {
        return 0;
    }

    size_t held = 0;
    for (size_t i = 0; i < rm->count; i++) {
        if (rm->resources[i]->owner_thread_id == thread_id) {
            held++;
        }
    }
    pthread_mutex_unlock(&rm->lock);
    return held;
}

int rm_set_aging(ResourceManager* rm, bool enabled) {
    if (rm == NULL) {
        return EINVAL;
    }

    int err = pthread_mutex_lock(&rm->lock);
    if (err != 0) {
        return err;
    }
    rm->aging = enabled;
    return pthread_mutex_unlock(&rm->lock);
}

bool rm_aging_enabled(ResourceManager* rm) {
    if (rm == NULL || pthread_mutex_lock(&rm->lock) != 0) {
        return false;
    }
    bool enabled = rm->aging;
    pthread_mutex_unlock(&rm->lock);
    return enabled;
}

int rm_bypass_count(ResourceManager* rm, int thread_id) {
    if (rm == NULL || thread_id < 0 || thread_id >= MAX_THREADS || pthread_mutex_lock(&rm->lock) != 0) {
        return 0;
    }
    int count = request_is_live(rm, thread_id, now_ms()) ? rm->bypassed[thread_id] : 0;
    pthread_mutex_unlock(&rm->lock);
    return count;
}
