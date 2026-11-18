#include "resource_manager.h"
#include "constants.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>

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

    err = lock(resource);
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

static int blocking_release(ResourceManager* rm, int thread_id, int resource_id) {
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

const AllocationPolicy rm_blocking_policy = {
    blocking_request,
    blocking_release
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
