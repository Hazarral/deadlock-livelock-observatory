#include <resource_manager.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

// dummy implementation

ResourceManager* rm_init(WaitForGraph* wfg, AllocationPolicy* policy) {
    if (wfg == NULL || policy == NULL) {
        return NULL;
    }

    ResourceManager* rm = malloc(sizeof(ResourceManager));
    if (rm == NULL) {
        return NULL;
    }

    memset(rm->resources, 0, sizeof(rm->resources));
    rm->resource_count = 0;
    rm->policy = policy;
    rm->wfg = wfg;

    if (pthread_mutex_init(&rm->rmLock, NULL) != 0) {
        free(rm);
        return NULL;
    }

    return rm;
}

int rm_destroy(ResourceManager* rm) {
    if (rm == NULL) {
        return EINVAL;
    }

    const int err = pthread_mutex_destroy(&rm->rmLock);
    if (err != 0) {
        return err;
    }

    free(rm);
    return 0;
}

int rm_acquire(ResourceManager* rm, int thread_id, int resource_id) {
    if (rm == NULL) {
        return EINVAL;
    }

    (void)thread_id;
    (void)resource_id;
    return 0;
}

int rm_release(ResourceManager* rm, int thread_id, int resource_id) {
    if (rm == NULL) {
        return EINVAL;
    }

    (void)thread_id;
    (void)resource_id;
    return 0;
}

int rm_set_policy(ResourceManager* rm, AllocationPolicy* policy) {
    if (rm == NULL || policy == NULL) {
        return EINVAL;
    }

    (void)policy;
    return 0;
}

Resource* rm_get_resource(ResourceManager* rm, int resource_id) {
    if (rm == NULL || resource_id < 0 || resource_id >= MAX_RESOURCES) {
        return NULL;
    }

    return NULL;
}
