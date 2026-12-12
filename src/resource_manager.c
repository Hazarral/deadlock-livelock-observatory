//nanosleep and timedlock are POSIX, and CMAKE_C_EXTENSIONS is OFF
#define _POSIX_C_SOURCE 200809L
#include "resource_manager.h"
#include "constants.h"

#include <errno.h>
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

//Policies
//Every policy shares the same release: only the recorded owner may release, and
//the owner is cleared before the mutex is unlocked so nobody sees a free mutex
//that still claims an owner. The policies only differ in how request waits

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

    resource->owner_thread_id = UNINITIALIZED_OWNER_ID;
    pthread_mutex_unlock(&rm->lock);

    return unlock(resource);
}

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
//*edge_owner is the owner the edge currently points at, -1 when there is none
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
//0 on success (owner recorded), EBUSY when held, ENOENT when not managed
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

//Try-lock in a loop, waiting for the owner to release voluntarily, never preempting
//max_attempts < 0 waits forever (hold-and-wait), otherwise ETIMEDOUT once the
//bound is spent (bounded retry). The wait-for edge tracks the owner meanwhile
static int polling_request(ResourceManager* rm, int thread_id, int resource_id, int max_attempts) {
    int edge_owner = UNINITIALIZED_OWNER_ID;

    for (int attempt = 0; max_attempts < 0 || attempt < max_attempts; attempt++) {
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

        if (max_attempts >= 0 && attempt + 1 >= max_attempts) {
            break;
        }
        sleep_ms(RM_BOUNDED_RETRY_DELAY_MS);
    }

    if (rm->wfg != NULL && edge_owner != UNINITIALIZED_OWNER_ID) {
        wfg_remove_dependency(rm->wfg, thread_id, edge_owner);
    }
    return ETIMEDOUT;
}

//Waits on the resource mutex itself until it succeeds, never preempting the owner
//timed_slices waits in 10 ms timedlock slices and retries the slice, the plain
//wait is a single lock() call, neither version ever gives up or preempts
static int locking_request(ResourceManager* rm, int thread_id, int resource_id, bool timed_slices) {
    int err = pthread_mutex_lock(&rm->lock);
    if (err != 0) {
        return err;
    }

    Resource* resource = find_resource(rm, resource_id);
    if (resource == NULL) {
        pthread_mutex_unlock(&rm->lock);
        return ENOENT;
    }

    int owner = resource->owner_thread_id;

    //Record who this thread is about to wait for, before blocking
    //The owner may change before we actually get the resource, the edge is then stale
    //for a moment, and it is cleared once the resource has been acquired
    if (rm->wfg != NULL && owner != UNINITIALIZED_OWNER_ID && owner != thread_id) {
        err = wfg_add_dependency(rm->wfg, thread_id, owner);
        if (err != 0) {
            pthread_mutex_unlock(&rm->lock);
            return err;
        }
    }

    //Never block while holding the manager lock, or one waiting thread would freeze the whole manager
    //Resources are only destroyed in rm_destroy, so the pointer stays valid
    pthread_mutex_unlock(&rm->lock);

    if (!timed_slices) {
        err = lock(resource);
    } else {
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
    }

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

//Blocking policy: sleep in the lock until the resource is free
static int blocking_request(ResourceManager* rm, int thread_id, int resource_id) {
    return locking_request(rm, thread_id, resource_id, false);
}

//No-preemption policy: timed slices until the owner releases voluntarily, the
//resource is never taken from its owner and the wait never gives up
static int no_preemption_request(ResourceManager* rm, int thread_id, int resource_id) {
    return locking_request(rm, thread_id, resource_id, true);
}

//Hold-and-wait policy: poll forever, resources already held by the caller
//stay held while it waits for this one, exactly the hold-and-wait condition
static int hold_and_wait_request(ResourceManager* rm, int thread_id, int resource_id) {
    return polling_request(rm, thread_id, resource_id, -1);
}

//Try-lock policy: one attempt, EBUSY right away when the resource is held
static int try_lock_request(ResourceManager* rm, int thread_id, int resource_id) {
    return try_acquire_once(rm, thread_id, resource_id);
}

//Bounded-retry policy: poll for a bounded number of tries, then ETIMEDOUT
static int bounded_retry_request(ResourceManager* rm, int thread_id, int resource_id) {
    return polling_request(rm, thread_id, resource_id, RM_BOUNDED_RETRY_ATTEMPTS);
}

const AllocationPolicy rm_blocking_policy = {
    blocking_request,
    common_release
};

const AllocationPolicy rm_no_preemption_policy = {
    no_preemption_request,
    common_release
};

const AllocationPolicy rm_hold_and_wait_policy = {
    hold_and_wait_request,
    common_release
};

const AllocationPolicy rm_try_lock_policy = {
    try_lock_request,
    common_release
};

const AllocationPolicy rm_bounded_retry_policy = {
    bounded_retry_request,
    common_release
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

    return policy->request(rm, thread_id, resource_id);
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

    return policy->release(rm, thread_id, resource_id);
}

int rm_set_policy(ResourceManager* rm, const AllocationPolicy* policy) {
    if (rm == NULL || policy == NULL || policy->request == NULL || policy->release == NULL) {
        return EINVAL;
    }

    int err = pthread_mutex_lock(&rm->lock);
    if (err != 0) {
        return err;
    }
    rm->policy = policy;

    return pthread_mutex_unlock(&rm->lock);
}
