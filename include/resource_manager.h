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
    //How many times the worker should retry EBUSY before giving up.
    //0 means the policy is blocking or single-shot non-blocking.
    int retry_limit;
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

//Implementing additional policies
extern const AllocationPolicy rm_prevention_policy;    //hold-and-wait prevention
extern const AllocationPolicy rm_avoidance_policy;     //banker algorithm
extern const AllocationPolicy rm_nonblocking_policy;   //one trylock, EBUSY when busy
extern const AllocationPolicy rm_bounded_retry_policy; //non-blocking + worker retry budget
extern const AllocationPolicy rm_ordered_policy;       //ordered blocking, validates the highest held resource id

//Lock-acquisition policies from #11: names a .dlo scenario can select through
//the runner registry. hold_and_wait polls forever, no_preemption waits in
//timed-lock slices (both can deadlock like blocking), try_lock never waits.
//bounded_retry above is the upstream worker-driven variant (non-blocking
//request plus retry_limit), so it is not redefined here.
extern const AllocationPolicy rm_hold_and_wait_policy;  //poll try-lock forever while holding any
extern const AllocationPolicy rm_no_preemption_policy;  //timed-lock slices, never preempts the owner
extern const AllocationPolicy rm_try_lock_policy;       //single try-lock, EBUSY when busy

//Poll interval of rm_hold_and_wait_policy, in milliseconds
#define RM_HOLD_AND_WAIT_POLL_MS 1

//Hard cap for the bounded retry policy. The livelock detector should use a
//lower threshold (the runner default is 1000) so it can report before this.
#define RM_BOUNDED_RETRY_LIMIT (10000)

#define RM_DEFAULT_CAPACITY 4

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

//EBUSY retry budget of the current policy, 0 when it must not retry
int rm_retry_limit(ResourceManager* rm);

#endif // RESOURCE_MANAGER_H
