#ifndef RESOURCEMANAGER_H
#define RESOURCEMANAGER_H

#include <pthread.h>
#include <constants.h>
#include <resource.h>
#include <wfg.h>
#include <allocation_policy.h>

typedef struct ResourceManager {
    Resource* resources[MAX_RESOURCES];
    int resource_count;
    AllocationPolicy* policy;
    WaitForGraph* wfg;
    pthread_mutex_t rmLock;
} ResourceManager;

ResourceManager* rm_init(WaitForGraph* wfg, AllocationPolicy* policy);

int rm_destroy(ResourceManager* rm);
int rm_acquire(ResourceManager* rm, int thread_id, int resource_id);
int rm_release(ResourceManager* rm, int thread_id, int resource_id);
int rm_set_policy(ResourceManager* rm, AllocationPolicy* policy);
Resource* rm_get_resource(ResourceManager* rm, int resource_id);

#endif // RESOURCEMANAGER_H
