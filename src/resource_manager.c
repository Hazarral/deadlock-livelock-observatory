//nanosleep, clock_gettime and timedlock are POSIX, and CMAKE_C_EXTENSIONS is OFF
#define _POSIX_C_SOURCE 200809L
#include "resource_manager.h"
#include "constants.h"
#include "obs_log.h"

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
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
static int acquire_nowait(ResourceManager* rm, Resource* resource, int thread_id) {
    int err = try_acquire_locked(resource, thread_id);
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
//Waits for a resource, releasing rm->lock while blocked.
static int acquire_wait(ResourceManager* rm, Resource* resource, int thread_id) {
    int owner = resource->owner_thread_id;

    //Record who this thread is about to wait for, before blocking
    //The owner may change before we actually get the resource, the edge is then stale
    //for a moment, and it is cleared once the resource has been acquired
    if (rm->wfg != NULL && owner != UNINITIALIZED_OWNER_ID && owner != thread_id) {
        int err = wfg_add_dependency(rm->wfg, thread_id, owner);
        if (err != 0) {
            pthread_mutex_unlock(&rm->lock);
            return err;
        }
    }

    //Never block while holding the manager lock, or one waiting thread would freeze the whole manager
    //Resources are only destroyed in rm_destroy, so the pointer stays valid
    pthread_mutex_unlock(&rm->lock);

    int err = lock(resource);
    if (err != 0) {
        if (rm->wfg != NULL) {
            wfg_clear(rm->wfg, thread_id);
        }
        return err;
    }

    //We now own the resource and are no longer waiting for anyone
    pthread_mutex_lock(&rm->lock);
    resource->owner_thread_id = thread_id;
    pthread_mutex_unlock(&rm->lock);

    if (rm->wfg != NULL) {
        return wfg_clear(rm->wfg, thread_id);
    }
    return 0;
}


//Helpers for the hold-and-wait polling policy (see rm_hold_and_wait_policy)
static void sleep_ms(int ms) {
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}

//Reads the owner under the manager lock, ENOENT if the resource is not managed
static int peek_owner(ResourceManager* rm, int resource_id, int* owner) {
    int err = pthread_mutex_lock(&rm->lock);
    if (err != 0) {
        return err;
    }

    Resource* resource = find_resource(rm, resource_id);
    if (resource == NULL) {
        pthread_mutex_unlock(&rm->lock);
        return ENOENT;
    }

    *owner = resource->owner_thread_id;
    return pthread_mutex_unlock(&rm->lock);
}

//Keeps the wait-for edge pointed at the current owner while polling
//*edge_owner is the owner the edge currently points at, UNINITIALIZED_OWNER_ID when there is none
static void refresh_wait_edge(ResourceManager* rm, int thread_id, int resource_id, int* edge_owner) {
    if (rm->wfg == NULL) {
        return;
    }

    int owner;
    if (peek_owner(rm, resource_id, &owner) != 0 ||
        owner == UNINITIALIZED_OWNER_ID || owner == thread_id) {
        if (*edge_owner != UNINITIALIZED_OWNER_ID) {
            wfg_remove_dependency(rm->wfg, thread_id, *edge_owner);
            *edge_owner = UNINITIALIZED_OWNER_ID;
        }
        return;
    }

    if (*edge_owner != owner) {
        if (*edge_owner != UNINITIALIZED_OWNER_ID) {
            wfg_remove_dependency(rm->wfg, thread_id, *edge_owner);
        }
        wfg_add_dependency(rm->wfg, thread_id, owner);
        *edge_owner = owner;
    }
}

//One try-lock attempt, never waits and records no wait-for edge
//0 on success (owner recorded), EBUSY when held by another thread,
//EDEADLK when already owned by the caller, ENOENT when not managed
static int try_acquire_once(ResourceManager* rm, int thread_id, int resource_id) {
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

    //Never block while holding the manager lock, or one trying thread would freeze the whole manager
    //Resources are only destroyed in rm_destroy, so the pointer stays valid
    pthread_mutex_unlock(&rm->lock);

    err = pthread_mutex_trylock(&resource->mutex);
    if (err != 0) {
        return err;
    }

    pthread_mutex_lock(&rm->lock);
    resource->owner_thread_id = thread_id;
    pthread_mutex_unlock(&rm->lock);
    return 0;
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
        return acquire_nowait(rm, resource, thread_id);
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

    err = acquire_nowait(rm, resource, thread_id);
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

    return acquire_nowait(rm, resource, thread_id);
}


//Hold-and-wait policy: poll with try-lock forever, resources already held by
//the caller stay held while it waits for this one, exactly the hold-and-wait
//condition. Like blocking it can deadlock, the wait is just polling (with the
//wait-for edge tracking the current owner) instead of sleeping in the lock.
//The bounded variant is rm_bounded_retry_policy above, whose retries are
//driven by the worker through retry_limit, not by polling here.
static int hold_and_wait_request(ResourceManager* rm, int thread_id, int resource_id) {
    if (thread_id < 0 || thread_id >= MAX_THREADS) {
        return EINVAL;
    }

    int edge_owner = UNINITIALIZED_OWNER_ID;

    for (;;) {
        int err = try_acquire_once(rm, thread_id, resource_id);
        if (err == 0) {
            if (rm->wfg != NULL && edge_owner != UNINITIALIZED_OWNER_ID) {
                wfg_remove_dependency(rm->wfg, thread_id, edge_owner);
            }
            return 0;
        }
        if (err != EBUSY) {
            if (rm->wfg != NULL && edge_owner != UNINITIALIZED_OWNER_ID) {
                wfg_remove_dependency(rm->wfg, thread_id, edge_owner);
            }
            return err;
        }

        refresh_wait_edge(rm, thread_id, resource_id, &edge_owner);
        sleep_ms(RM_HOLD_AND_WAIT_POLL_MS);
    }
}

//No-preemption policy: wait in 10 ms timed-lock slices until the owner
//releases voluntarily. The resource is never taken from its owner and the
//wait never gives up, so it can deadlock like blocking.
static int no_preemption_request(ResourceManager* rm, int thread_id, int resource_id) {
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

    int owner = resource->owner_thread_id;

    //Record who this thread is about to wait for, before blocking, as in acquire_wait
    if (rm->wfg != NULL && owner != UNINITIALIZED_OWNER_ID && owner != thread_id) {
        err = wfg_add_dependency(rm->wfg, thread_id, owner);
        if (err != 0) {
            pthread_mutex_unlock(&rm->lock);
            return err;
        }
    }

    //Never block while holding the manager lock, or one waiting thread would freeze the whole manager
    pthread_mutex_unlock(&rm->lock);

    do {
        struct timespec deadline;
        clock_gettime(CLOCK_REALTIME, &deadline);
        deadline.tv_nsec += 10 * 1000 * 1000L;
        if (deadline.tv_nsec >= 1000000000L) {
            deadline.tv_nsec -= 1000000000L;
            deadline.tv_sec++;
        }
        err = pthread_mutex_timedlock(&resource->mutex, &deadline);
    } while (err == ETIMEDOUT);

    if (err != 0) {
        if (rm->wfg != NULL) {
            wfg_clear(rm->wfg, thread_id);
        }
        return err;
    }

    //We now own the resource and are no longer waiting for anyone
    pthread_mutex_lock(&rm->lock);
    resource->owner_thread_id = thread_id;
    pthread_mutex_unlock(&rm->lock);

    if (rm->wfg != NULL) {
        return wfg_clear(rm->wfg, thread_id);
    }
    return 0;
}

//Try-lock policy: one attempt, EBUSY right away when another thread holds the
//resource. Same behaviour as rm_nonblocking_policy, kept under the try_lock
//name a .dlo scenario selects; the caller (e.g. the worker) decides any retry.
static int try_lock_request(ResourceManager* rm, int thread_id, int resource_id) {
    if (thread_id < 0 || thread_id >= MAX_THREADS) {
        return EINVAL;
    }

    return try_acquire_once(rm, thread_id, resource_id);
}

const AllocationPolicy rm_blocking_policy = {
    blocking_request,
    common_release,
    0
};

const AllocationPolicy rm_hold_and_wait_policy = {
    hold_and_wait_request,
    common_release,
    0
};

const AllocationPolicy rm_no_preemption_policy = {
    no_preemption_request,
    common_release,
    0
};

const AllocationPolicy rm_try_lock_policy = {
    try_lock_request,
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
    0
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
    pthread_mutex_unlock(&rm->lock);

    int result = policy->request(rm, thread_id, resource_id);
    obs_log_acquire(thread_id, resource_id, result);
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
