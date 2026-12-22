#ifndef RESOURCE_MANAGER_H
#define RESOURCE_MANAGER_H

#include <stdbool.h>
#include <stddef.h>
#include <pthread.h>

#include "constants.h"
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
    //How many times the worker should retry a retryable denial (EBUSY or EAGAIN) before giving up.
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
    //Set by rm_cancel, never cleared
    bool cancelled[MAX_THREADS];
    //Protects resources, count, capacity, policy, cancelled and the owner of every resource
    //It is never held while a thread is blocked waiting for a resource
    pthread_mutex_t lock;

    //---- Starvation and aging (Lecture 5) ----
    //Only requests that are RETRIED (bounded retry policy) are remembered here.
    //Blocking and single-shot requests are never tracked, so for them nothing changes.
    bool tracking;                   //true once any request was remembered
    int want[MAX_THREADS];           //resource id the thread keeps asking for, -1 = nothing
    long want_since_ms[MAX_THREADS]; //when it started asking, its age for aging
    long want_seen_ms[MAX_THREADS];  //when it last asked, older requests are forgotten
    //How often another thread got the resource although this thread had asked first.
    //A thread that keeps being passed over is starving.
    int bypassed[MAX_THREADS];
    //AGING: a retried request may only be granted if no OLDER request for the same resource
    //is still waiting. The waiting time is the priority, so the thread that has waited longest
    //is served first and nobody waits forever. Off by default
    bool aging;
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

//Hard cap for the bounded retry policy. The livelock detector should use a
//lower threshold (the runner default is 1000) so it can report before this.
#define RM_BOUNDED_RETRY_LIMIT (10000)

#define RM_DEFAULT_CAPACITY 4

//A blocked thread looks for a cancel request this often
#define RM_WAIT_SLICE_MS (10)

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

//Cancels a thread for the lifetime of the manager: a wait it is in, or any request it
//makes later, returns ECANCELED. It keeps its resources until it releases them itself.
int rm_cancel(ResourceManager* rm, int thread_id);

bool rm_is_cancelled(ResourceManager* rm, int thread_id);

//Number of resources the thread owns right now
size_t rm_held_count(ResourceManager* rm, int thread_id);

//Retry budget for EBUSY/EAGAIN of the current policy, 0 when it must not retry
int rm_retry_limit(ResourceManager* rm);

//A request that was not repeated for this long is forgotten (the thread gave up or ended)
#define RM_REQUEST_STALE_MS (100)

//Aging for retried requests (Lecture 5), off by default, can be switched on while threads run
int rm_set_aging(ResourceManager* rm, bool enabled);
bool rm_aging_enabled(ResourceManager* rm);

//How many times the thread was passed over on the request it keeps retrying, 0 when none
int rm_bypass_count(ResourceManager* rm, int thread_id);

#endif // RESOURCE_MANAGER_H
