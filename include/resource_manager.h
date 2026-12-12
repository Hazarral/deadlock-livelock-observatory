#ifndef RESOURCE_MANAGER_H
#define RESOURCE_MANAGER_H

#include <stddef.h>
#include <pthread.h>

#include "resource.h"
#include "wfg.h"

//Forward declarations, so the policy can take the manager as a parameter
//and the manager can hold a pointer to the policy
typedef struct ResourceManager ResourceManager;
typedef struct AllocationPolicy AllocationPolicy;

//The allocation policy is the "interface" of the manager, implemented as function pointers
//Every function receives the manager itself as the first parameter, otherwise
//it would have no way of reaching the manager's members
//Both functions return 0 on success and an errno value on failure
struct AllocationPolicy {
    int (*request)(ResourceManager* rm, int thread_id, int resource_id);
    int (*release)(ResourceManager* rm, int thread_id, int resource_id);
};

struct ResourceManager {
    //Array of pointers instead of an array of Resource values
    //realloc may move the array, and a pthread_mutex_t must never be moved while in use
    Resource** resources;
    size_t count;
    size_t capacity;
    const AllocationPolicy* policy;
    WaitForGraph* wfg; //not owned by the manager, may be NULL
    //Protects resources, count, capacity, policy and the owner of every resource
    //It is never held while a thread is blocked waiting for a resource
    pthread_mutex_t lock;
};

//The default policy: the requesting thread blocks until the resource is free
//Nothing prevents deadlock, which is the point of the observatory
extern const AllocationPolicy rm_blocking_policy;

//The hold-and-wait policy: the requesting thread polls with try-lock (1 ms
//between tries) and keeps whatever it already holds while waiting, forever
//Like blocking it can deadlock, the wait is just polling instead of sleeping in the lock
extern const AllocationPolicy rm_hold_and_wait_policy;

//The no-preemption policy: the requesting thread waits in timed-lock slices
//but never gives up and never takes the resource from its owner, it only
//proceeds after the owner releases voluntarily, so it can deadlock like blocking
extern const AllocationPolicy rm_no_preemption_policy;

//The try-lock policy: a single try, EBUSY when the resource is held
//It never waits, so it cannot deadlock, the caller must handle EBUSY itself
extern const AllocationPolicy rm_try_lock_policy;

//The bounded-retry policy: polls with try-lock for RM_BOUNDED_RETRY_ATTEMPTS
//tries (RM_BOUNDED_RETRY_DELAY_MS apart), then fails with ETIMEDOUT
//A short holder still lets the waiter through, a deadlocked cycle is broken
//instead of lasting forever, at the price of the failed request
extern const AllocationPolicy rm_bounded_retry_policy;

#define RM_DEFAULT_CAPACITY 4
#define RM_BOUNDED_RETRY_ATTEMPTS 100
#define RM_BOUNDED_RETRY_DELAY_MS 1

//initial_capacity == 0 uses RM_DEFAULT_CAPACITY, policy == NULL uses rm_blocking_policy
//wfg may be NULL, then no waiting relationships are recorded
//Returns NULL on failure
ResourceManager* rm_create(size_t initial_capacity, const AllocationPolicy* policy, WaitForGraph* wfg);

//Destroys every resource it holds, the policy and the wfg are not touched
//Every resource must be unlocked, otherwise the first error is returned
int rm_destroy(ResourceManager* rm);

//Creates a resource with the given id and doubles the buffer when it is full
//EEXIST if the id is already managed, ENOMEM if allocation fails
int rm_add_resource(ResourceManager* rm, int resource_id);

//thread_id must be non-negative, ENOENT if the resource is not managed
int rm_acquire(ResourceManager* rm, int thread_id, int resource_id);

//EPERM if the thread is not the owner
int rm_release(ResourceManager* rm, int thread_id, int resource_id);

int rm_set_policy(ResourceManager* rm, const AllocationPolicy* policy);

#endif // RESOURCE_MANAGER_H
