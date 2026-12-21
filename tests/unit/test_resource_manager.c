#define _POSIX_C_SOURCE 199309L
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <pthread.h>
#include <time.h>

#include "constants.h"
#include "resource_manager.h"

static void test_create_destroy(void) {
    ResourceManager* rm = rm_create(0, NULL, NULL);

    assert(rm != NULL);
    assert(rm->count == 0);
    assert(rm->capacity == RM_DEFAULT_CAPACITY);
    assert(rm->policy == &rm_blocking_policy);
    assert(rm->wfg == NULL);
    assert(rm_destroy(rm) == 0);

    printf("[PASS] create_destroy\n");
}

static void test_buffer_doubles(void) {
    ResourceManager* rm = rm_create(2, NULL, NULL);
    assert(rm != NULL);
    assert(rm->capacity == 2);

    assert(rm_add_resource(rm, 0) == 0);
    assert(rm_add_resource(rm, 1) == 0);
    assert(rm->count == 2);
    assert(rm->capacity == 2); //full, but not grown yet

    assert(rm_add_resource(rm, 2) == 0);
    assert(rm->capacity == 4);

    for (int id = 3; id < 20; id++) {
        assert(rm_add_resource(rm, id) == 0);
    }

    //2 -> 4 -> 8 -> 16 -> 32
    assert(rm->count == 20);
    assert(rm->capacity == 32);

    //Every resource must still be reachable after the buffer moved
    for (int id = 0; id < 20; id++) {
        assert(rm_acquire(rm, 0, id) == 0);
        assert(rm_release(rm, 0, id) == 0);
    }

    assert(rm_destroy(rm) == 0);

    printf("[PASS] buffer_doubles\n");
}

static void test_duplicate_and_unknown(void) {
    ResourceManager* rm = rm_create(0, NULL, NULL);
    assert(rm != NULL);

    assert(rm_add_resource(rm, 7) == 0);
    assert(rm_add_resource(rm, 7) == EEXIST);
    assert(rm->count == 1);

    assert(rm_acquire(rm, 0, 99) == ENOENT);
    assert(rm_release(rm, 0, 99) == ENOENT);

    assert(rm_destroy(rm) == 0);

    printf("[PASS] duplicate_and_unknown\n");
}

static void test_acquire_release_owner(void) {
    ResourceManager* rm = rm_create(0, NULL, NULL);
    assert(rm != NULL);
    assert(rm_add_resource(rm, 1) == 0);

    assert(rm->resources[0]->owner_thread_id == UNINITIALIZED_OWNER_ID);

    assert(rm_acquire(rm, 3, 1) == 0);
    assert(rm->resources[0]->owner_thread_id == 3);

    //Only the owner can release
    assert(rm_release(rm, 4, 1) == EPERM);
    assert(rm->resources[0]->owner_thread_id == 3);

    assert(rm_release(rm, 3, 1) == 0);
    assert(rm->resources[0]->owner_thread_id == UNINITIALIZED_OWNER_ID);

    //Releasing a free resource is not allowed either
    assert(rm_release(rm, 3, 1) == EPERM);

    assert(rm_destroy(rm) == 0);

    printf("[PASS] acquire_release_owner\n");
}

static int counting_request_calls = 0;

static int counting_request(ResourceManager* rm, int thread_id, int resource_id) {
    (void)rm;
    (void)thread_id;
    (void)resource_id;
    counting_request_calls++;
    return 0;
}

static int counting_release(ResourceManager* rm, int thread_id, int resource_id) {
    (void)rm;
    (void)thread_id;
    (void)resource_id;
    return 0;
}

static void test_custom_policy(void) {
    const AllocationPolicy counting_policy = { counting_request, counting_release, 0 };
    ResourceManager* rm = rm_create(0, &counting_policy, NULL);
    assert(rm != NULL);
    assert(rm->policy == &counting_policy);

    assert(rm_acquire(rm, 0, 1) == 0);
    assert(counting_request_calls == 1);

    //Switching policy at runtime
    assert(rm_set_policy(rm, &rm_blocking_policy) == 0);
    assert(rm->policy == &rm_blocking_policy);

    const AllocationPolicy incomplete = { counting_request, NULL, 0 };
    assert(rm_set_policy(rm, &incomplete) == EINVAL);

    const AllocationPolicy negative_retry = { counting_request, counting_release, -1 };
    assert(rm_set_policy(rm, &negative_retry) == EINVAL);

    assert(rm_set_policy(rm, NULL) == EINVAL);
    assert(rm->policy == &rm_blocking_policy);

    assert(rm_destroy(rm) == 0);

    printf("[PASS] custom_policy\n");
}

static void test_ordered_policy(void) {
    ResourceManager* rm = rm_create(0, &rm_ordered_policy, NULL);
    assert(rm != NULL);
    assert(rm_add_resource(rm, 1) == 0);
    assert(rm_add_resource(rm, 2) == 0);
    assert(rm_add_resource(rm, 3) == 0);

    //A thread that holds nothing may start anywhere
    assert(rm_acquire(rm, 0, 2) == 0);

    //Lower ids are rejected while 2 is held
    assert(rm_acquire(rm, 0, 1) == EDEADLK);

    //Higher ids are accepted
    assert(rm_acquire(rm, 0, 3) == 0);

    //Re-acquiring the same resource is rejected too
    assert(rm_acquire(rm, 0, 3) == EDEADLK);

    assert(rm_release(rm, 0, 3) == 0);
    assert(rm_release(rm, 0, 2) == 0);

    //After releasing everything, a new ascending sequence is allowed
    assert(rm_acquire(rm, 0, 1) == 0);
    assert(rm_acquire(rm, 0, 2) == 0);
    assert(rm_acquire(rm, 0, 3) == 0);
    assert(rm_release(rm, 0, 3) == 0);
    assert(rm_release(rm, 0, 2) == 0);
    assert(rm_release(rm, 0, 1) == 0);

    assert(rm_destroy(rm) == 0);

    printf("[PASS] ordered_policy\n");
}

static void test_nonblocking_policy(void) {
    assert(rm_nonblocking_policy.retry_limit == 0);

    ResourceManager* rm = rm_create(0, &rm_nonblocking_policy, NULL);
    assert(rm != NULL);
    assert(rm_retry_limit(rm) == 0);
    assert(rm_add_resource(rm, 1) == 0);

    //Uncontended acquisition succeeds immediately
    assert(rm_acquire(rm, 1, 1) == 0);
    assert(rm_release(rm, 1, 1) == 0);

    //A busy resource is reported immediately, without blocking or retrying
    assert(rm_acquire(rm, 0, 1) == 0);
    assert(rm_acquire(rm, 1, 1) == EBUSY);

    //Once released, the same request succeeds
    assert(rm_release(rm, 0, 1) == 0);
    assert(rm_acquire(rm, 1, 1) == 0);

    //Re-acquiring what we already own is an error
    assert(rm_acquire(rm, 1, 1) == EDEADLK);
    assert(rm_release(rm, 1, 1) == 0);

    assert(rm_destroy(rm) == 0);

    printf("[PASS] nonblocking_policy\n");
}

static void test_bounded_retry_policy(void) {
    //The policy itself is non-blocking; the budget tells the worker to retry
    assert(rm_bounded_retry_policy.retry_limit == RM_BOUNDED_RETRY_LIMIT);

    ResourceManager* rm = rm_create(0, &rm_bounded_retry_policy, NULL);
    assert(rm != NULL);
    assert(rm_retry_limit(rm) == RM_BOUNDED_RETRY_LIMIT);
    assert(rm_add_resource(rm, 1) == 0);

    //One rm_acquire is one attempt; the worker performs the retry loop
    assert(rm_acquire(rm, 1, 1) == 0);
    assert(rm_release(rm, 1, 1) == 0);

    assert(rm_acquire(rm, 0, 1) == 0);
    assert(rm_acquire(rm, 1, 1) == EBUSY);

    //Once released, the same request succeeds
    assert(rm_release(rm, 0, 1) == 0);
    assert(rm_acquire(rm, 1, 1) == 0);

    //Re-acquiring what we already own is an error
    assert(rm_acquire(rm, 1, 1) == EDEADLK);
    assert(rm_release(rm, 1, 1) == 0);

    assert(rm_destroy(rm) == 0);

    printf("[PASS] bounded_retry_policy\n");
}

static void test_prevention_policy(void) {
    ResourceManager* rm = rm_create(0, &rm_prevention_policy, NULL);
    assert(rm != NULL);
    assert(rm_add_resource(rm, 1) == 0);
    assert(rm_add_resource(rm, 2) == 0);
    assert(rm_add_resource(rm, 3) == 0);

    //Thread 0 holds 1, thread 1 holds 2
    assert(rm_acquire(rm, 0, 1) == 0);
    assert(rm_acquire(rm, 1, 2) == 0);

    //Thread 0 may not wait for 2 while holding 1
    assert(rm_acquire(rm, 0, 2) == EBUSY);

    //Taking a free resource is still allowed, because no waiting is involved
    assert(rm_acquire(rm, 0, 3) == 0);
    assert(rm_release(rm, 0, 3) == 0);

    //Only the owner may release
    assert(rm_release(rm, 2, 1) == EPERM);

    //Once 2 is free, thread 0 can take it without waiting
    assert(rm_release(rm, 1, 2) == 0);
    assert(rm_acquire(rm, 0, 2) == 0);

    //Re-acquiring what we already own is an error
    assert(rm_acquire(rm, 0, 2) == EDEADLK);
    assert(rm_release(rm, 0, 2) == 0);
    assert(rm_release(rm, 0, 1) == 0);

    assert(rm_destroy(rm) == 0);

    printf("[PASS] prevention_policy\n");
}

static void test_avoidance_policy(void) {
    ResourceManager* rm = rm_create(0, &rm_avoidance_policy, NULL);
    assert(rm != NULL);
    assert(rm_add_resource(rm, 1) == 0);
    assert(rm_add_resource(rm, 2) == 0);

    //One holder may safely take both resources
    assert(rm_acquire(rm, 0, 1) == 0);
    assert(rm_acquire(rm, 0, 2) == 0);
    assert(rm_release(rm, 0, 2) == 0);
    assert(rm_release(rm, 0, 1) == 0);

    //With thread 0 holding 1, thread 1 taking 2 would leave an unsafe state
    assert(rm_acquire(rm, 0, 1) == 0);
    assert(rm_acquire(rm, 1, 2) == EAGAIN);

    //After thread 0 releases, the same request becomes safe
    assert(rm_release(rm, 0, 1) == 0);
    assert(rm_acquire(rm, 1, 2) == 0);

    //A second holder is still rejected
    assert(rm_acquire(rm, 0, 1) == EAGAIN);

    //The same holder can take the second free resource
    assert(rm_acquire(rm, 1, 1) == 0);

    //Re-acquiring what we already own is an error
    assert(rm_acquire(rm, 1, 2) == EDEADLK);

    assert(rm_release(rm, 1, 1) == 0);
    assert(rm_release(rm, 1, 2) == 0);

    //Unknown resources are still reported correctly
    assert(rm_acquire(rm, 0, 99) == ENOENT);

    assert(rm_destroy(rm) == 0);

    printf("[PASS] avoidance_policy\n");
}

static void test_shared_release_semantics(void) {
    const AllocationPolicy* policies[] = {
        &rm_blocking_policy,
        &rm_prevention_policy,
        &rm_avoidance_policy,
        &rm_nonblocking_policy,
        &rm_bounded_retry_policy,
        &rm_ordered_policy
    };

    for (size_t i = 0; i < sizeof(policies) / sizeof(policies[0]); i++) {
        ResourceManager* rm = rm_create(0, policies[i], NULL);
        assert(rm != NULL);
        assert(rm_add_resource(rm, 1) == 0);

        assert(rm_acquire(rm, 0, 1) == 0);

        //Only the owner may release
        assert(rm_release(rm, 1, 1) == EPERM);
        assert(rm->resources[0]->owner_thread_id == 0);

        assert(rm_release(rm, 0, 1) == 0);
        assert(rm->resources[0]->owner_thread_id == UNINITIALIZED_OWNER_ID);

        //A free resource cannot be released again
        assert(rm_release(rm, 0, 1) == EPERM);

        assert(rm_destroy(rm) == 0);
    }

    printf("[PASS] shared_release_semantics\n");
}

static void test_null_and_invalid_arguments(void) {
    assert(rm_destroy(NULL) == EINVAL);
    assert(rm_add_resource(NULL, 1) == EINVAL);
    assert(rm_acquire(NULL, 0, 1) == EINVAL);
    assert(rm_release(NULL, 0, 1) == EINVAL);
    assert(rm_set_policy(NULL, &rm_blocking_policy) == EINVAL);

    ResourceManager* rm = rm_create(0, NULL, NULL);
    assert(rm != NULL);
    assert(rm_add_resource(rm, 1) == 0);
    assert(rm_acquire(rm, UNINITIALIZED_OWNER_ID, 1) == EINVAL);
    assert(rm_release(rm, UNINITIALIZED_OWNER_ID, 1) == EINVAL);
    assert(rm_destroy(rm) == 0);

    printf("[PASS] null_and_invalid_arguments\n");
}

typedef struct Waiter {
    ResourceManager* rm;
    int thread_id;
    int result;
} Waiter;

static void* wait_for_first_resource(void* arg) {
    Waiter* w = arg;
    w->result = rm_acquire(w->rm, w->thread_id, 0);
    return NULL;
}

static void pause_ms(int ms) {
    struct timespec ts = { 0, ms * 1000000L };
    nanosleep(&ts, NULL);
}

static bool waits_for(WaitForGraph* wfg, int waiter, int owner) {
    pthread_mutex_lock(&wfg->wfgLock);
    bool edge = wfg->adj[owner][waiter];
    pthread_mutex_unlock(&wfg->wfgLock);
    return edge;
}

static void test_cancel_before_wait(void) {
    ResourceManager* rm = rm_create(0, NULL, NULL);
    assert(rm != NULL);
    assert(rm_add_resource(rm, 0) == 0);

    assert(!rm_is_cancelled(rm, 1));
    assert(rm_cancel(rm, 1) == 0);
    assert(rm_is_cancelled(rm, 1));

    assert(rm_acquire(rm, 1, 0) == ECANCELED);
    assert(rm_held_count(rm, 1) == 0);
    assert(rm_acquire(rm, 0, 0) == 0); //the resource was left free for others
    assert(rm_release(rm, 0, 0) == 0);
    assert(rm_destroy(rm) == 0);

    printf("[PASS] cancel_before_wait\n");
}

static void test_cancel_wakes_blocked_waiter(void) {
    WaitForGraph* wfg = wfg_init();
    ResourceManager* rm = rm_create(0, NULL, wfg);
    assert(rm != NULL);
    assert(rm_add_resource(rm, 0) == 0);
    assert(rm_acquire(rm, 0, 0) == 0);

    Waiter w = { rm, 1, -1 };
    pthread_t thread;
    assert(pthread_create(&thread, NULL, wait_for_first_resource, &w) == 0);
    pause_ms(50);
    assert(waits_for(wfg, 1, 0));

    assert(rm_cancel(rm, 1) == 0);
    assert(pthread_join(thread, NULL) == 0);
    assert(w.result == ECANCELED);
    assert(!waits_for(wfg, 1, 0));
    assert(rm_held_count(rm, 0) == 1); //the owner is untouched

    assert(rm_release(rm, 0, 0) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);

    printf("[PASS] cancel_wakes_blocked_waiter\n");
}

static void test_wait_edge_follows_new_owner(void) {
    WaitForGraph* wfg = wfg_init();
    ResourceManager* rm = rm_create(0, NULL, wfg);
    assert(rm != NULL);
    assert(rm_add_resource(rm, 0) == 0);
    assert(rm_acquire(rm, 0, 0) == 0);

    Waiter w = { rm, 2, -1 };
    pthread_t thread;
    assert(pthread_create(&thread, NULL, wait_for_first_resource, &w) == 0);
    pause_ms(50);
    assert(waits_for(wfg, 2, 0));

    //hand the resource from thread 0 to thread 1 without ever letting the waiter in
    pthread_mutex_lock(&rm->lock);
    rm->resources[0]->owner_thread_id = 1;
    pthread_mutex_unlock(&rm->lock);
    pause_ms(50);
    assert(waits_for(wfg, 2, 1));
    assert(!waits_for(wfg, 2, 0));

    assert(rm_cancel(rm, 2) == 0);
    assert(pthread_join(thread, NULL) == 0);

    rm->resources[0]->owner_thread_id = 0;
    assert(rm_release(rm, 0, 0) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);

    printf("[PASS] wait_edge_follows_new_owner\n");
}

static void test_held_count_and_cancel_arguments(void) {
    ResourceManager* rm = rm_create(0, NULL, NULL);
    assert(rm != NULL);
    assert(rm_add_resource(rm, 0) == 0);
    assert(rm_add_resource(rm, 1) == 0);

    assert(rm_held_count(rm, 3) == 0);
    assert(rm_acquire(rm, 3, 0) == 0);
    assert(rm_acquire(rm, 3, 1) == 0);
    assert(rm_held_count(rm, 3) == 2);
    assert(rm_release(rm, 3, 0) == 0);
    assert(rm_release(rm, 3, 1) == 0);

    assert(rm_cancel(NULL, 0) == EINVAL);
    assert(rm_cancel(rm, -1) == EINVAL);
    assert(rm_cancel(rm, MAX_THREADS) == EINVAL);
    assert(rm_destroy(rm) == 0);

    printf("[PASS] held_count_and_cancel_arguments\n");
}

//---- Starvation and aging for retried requests (Lecture 5) ----

static void test_retried_request_is_counted_when_passed_over(void) {
    ResourceManager* rm = rm_create(0, &rm_bounded_retry_policy, NULL);
    assert(rm != NULL);
    assert(rm_add_resource(rm, 0) == 0);

    //Thread 0 holds R0, thread 1 asks and is refused: its request is remembered
    assert(rm_acquire(rm, 0, 0) == 0);
    assert(rm_acquire(rm, 1, 0) == EBUSY);
    assert(rm_bypass_count(rm, 1) == 0);

    //Thread 0 gives R0 back and takes it again before thread 1 retries: thread 1 was passed over
    for (int round = 1; round <= 3; round++) {
        assert(rm_release(rm, 0, 0) == 0);
        assert(rm_acquire(rm, 0, 0) == 0);
        assert(rm_acquire(rm, 1, 0) == EBUSY);
        assert(rm_bypass_count(rm, 1) == round);
    }

    //Once thread 1 gets it, its request and its count are gone
    assert(rm_release(rm, 0, 0) == 0);
    assert(rm_acquire(rm, 1, 0) == 0);
    assert(rm_bypass_count(rm, 1) == 0);
    assert(rm_release(rm, 1, 0) == 0);
    assert(rm_destroy(rm) == 0);
    printf("[PASS] retried_request_is_counted_when_passed_over\n");
}

static void test_aging_serves_the_longest_waiting_request(void) {
    ResourceManager* rm = rm_create(0, &rm_bounded_retry_policy, NULL);
    assert(rm_add_resource(rm, 0) == 0);
    assert(!rm_aging_enabled(rm));
    assert(rm_set_aging(rm, true) == 0);
    assert(rm_aging_enabled(rm));

    assert(rm_acquire(rm, 0, 0) == 0);
    assert(rm_acquire(rm, 1, 0) == EBUSY); //thread 1 starts waiting

    //Thread 0 releases and asks again at once, but thread 1 has waited longer: it goes first
    assert(rm_release(rm, 0, 0) == 0);
    assert(rm_acquire(rm, 0, 0) == EBUSY);
    assert(rm_acquire(rm, 1, 0) == 0);
    assert(rm_bypass_count(rm, 1) == 0);

    assert(rm_release(rm, 1, 0) == 0);
    assert(rm_destroy(rm) == 0);
    printf("[PASS] aging_serves_the_longest_waiting_request\n");
}

static void test_abandoned_request_expires(void) {
    //A thread that stopped retrying must not hold the others back forever
    ResourceManager* rm = rm_create(0, &rm_bounded_retry_policy, NULL);
    assert(rm_add_resource(rm, 0) == 0);
    assert(rm_set_aging(rm, true) == 0);
    assert(rm_acquire(rm, 0, 0) == 0);
    assert(rm_acquire(rm, 1, 0) == EBUSY); //thread 1 asks once, then gives up
    assert(rm_release(rm, 0, 0) == 0);

    pause_ms(RM_REQUEST_STALE_MS + 30);
    assert(rm_acquire(rm, 0, 0) == 0); //thread 1's old request no longer counts
    assert(rm_release(rm, 0, 0) == 0);
    assert(rm_destroy(rm) == 0);
    printf("[PASS] abandoned_request_expires\n");
}

static void test_blocking_requests_are_not_tracked(void) {
    //Only retried requests are remembered, the blocking policy behaves exactly as before
    ResourceManager* rm = rm_create(0, NULL, NULL);
    assert(rm_add_resource(rm, 0) == 0);
    assert(rm_acquire(rm, 0, 0) == 0);
    assert(rm_release(rm, 0, 0) == 0);
    assert(!rm->tracking);
    assert(rm_destroy(rm) == 0);
    printf("[PASS] blocking_requests_are_not_tracked\n");
}

static void test_cancel_ends_a_retried_request(void) {
    //A recovery victim gets nothing more, also under a policy that never waits
    ResourceManager* rm = rm_create(0, &rm_bounded_retry_policy, NULL);
    assert(rm_add_resource(rm, 0) == 0);
    assert(rm_cancel(rm, 1) == 0);
    assert(rm_acquire(rm, 1, 0) == ECANCELED);
    assert(rm_destroy(rm) == 0);
    printf("[PASS] cancel_ends_a_retried_request\n");
}

int main(void) {
    test_cancel_before_wait();
    test_cancel_wakes_blocked_waiter();
    test_wait_edge_follows_new_owner();
    test_held_count_and_cancel_arguments();
    test_create_destroy();
    test_buffer_doubles();
    test_duplicate_and_unknown();
    test_acquire_release_owner();
    test_custom_policy();
    test_ordered_policy();
    test_nonblocking_policy();
    test_bounded_retry_policy();
    test_prevention_policy();
    test_avoidance_policy();
    test_shared_release_semantics();
    test_null_and_invalid_arguments();
    test_retried_request_is_counted_when_passed_over();
    test_aging_serves_the_longest_waiting_request();
    test_abandoned_request_expires();
    test_blocking_requests_are_not_tracked();
    test_cancel_ends_a_retried_request();

    printf("All unit resource manager tests passed!\n");

    return 0;
}
