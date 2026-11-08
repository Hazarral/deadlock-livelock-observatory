#ifndef ALLOCATION_POLICY_H
#define ALLOCATION_POLICY_H

//forward declaration: policies only handle pointers to the manager
struct ResourceManager;

typedef struct AllocationPolicy {
    int (*requestResource)(struct ResourceManager* rm, int thread_id, int resource_id);
    int (*releaseResource)(struct ResourceManager* rm, int thread_id, int resource_id);
} AllocationPolicy;

#endif // ALLOCATION_POLICY_H
