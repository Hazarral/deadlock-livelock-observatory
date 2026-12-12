//nanosleep is POSIX, and CMAKE_C_EXTENSIONS is OFF
#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <time.h>

#include "constants.h"
#include "resource_manager.h"
#include "wfg.h"

#define NUM_THREADS 4
#define INCREMENTS_PER_THREAD 20000

#define HOLDER_TID 0
#define WAITER_TID 1

static void sleep_ms(long ms) {
    struct timespec ts = { 0, ms * 1000000L };
    nanosleep(&ts, NULL);
}

static bool edge_exists(WaitForGraph* wfg, int waiter_tid, int owner_tid) {
    pthread_mutex_lock(&wfg->wfgLock);
    bool result = wfg->adj[owner_tid][waiter_tid];
    pthread_mutex_unlock(&wfg->wfgLock);
    return result;
}

//Mutual exclusion through the manager

typedef struct {
    ResourceManager* rm;
    int thread_id;
    long* counter;
} CounterArgs;

static void* counter_worker(void* arg) {
    CounterArgs* args = (CounterArgs*)arg;

    for (int i = 0; i < INCREMENTS_PER_THREAD; i++) {
        assert(rm_acquire(args->rm, args->thread_id, 1) == 0);
        (*args->counter)++;
        assert(rm_release(args->rm, args->thread_id, 1) == 0);
    }

    return NULL;
}

static void test_mutual_exclusion(void) {
    WaitForGraph* wfg = wfg_init();
    ResourceManager* rm = rm_create(0, NULL, wfg);
    long counter = 0;
    CounterArgs args[NUM_THREADS];
    pthread_t threads[NUM_THREADS];

    assert(wfg != NULL);
    assert(rm != NULL);
    assert(rm_add_resource(rm, 1) == 0);

    for (int i = 0; i < NUM_THREADS; i++) {
        args[i].rm = rm;
        args[i].thread_id = i;
        args[i].counter = &counter;
        assert(pthread_create(&threads[i], NULL, counter_worker, &args[i]) == 0);
    }
    for (int i = 0; i < NUM_THREADS; i++) {
        assert(pthread_join(threads[i], NULL) == 0);
    }

    assert(counter == (long)NUM_THREADS * INCREMENTS_PER_THREAD);

    //Nobody is waiting anymore
    for (int waiter = 0; waiter < NUM_THREADS; waiter++) {
        for (int owner = 0; owner < NUM_THREADS; owner++) {
            assert(!edge_exists(wfg, waiter, owner));
        }
    }

    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);

    printf("[PASS] mutual_exclusion\n");
}

//A blocked thread shows up in the wait-for graph

typedef struct {
    ResourceManager* rm;
    int result;
} WaiterArgs;

static void* waiter(void* arg) {
    WaiterArgs* args = (WaiterArgs*)arg;

    args->result = rm_acquire(args->rm, WAITER_TID, 1);
    if (args->result == 0) {
        args->result = rm_release(args->rm, WAITER_TID, 1);
    }

    return NULL;
}

static void test_waiting_is_recorded(void) {
    WaitForGraph* wfg = wfg_init();
    ResourceManager* rm = rm_create(0, NULL, wfg);
    WaiterArgs args = { rm, -1 };
    pthread_t thread;

    assert(wfg != NULL);
    assert(rm != NULL);
    assert(rm_add_resource(rm, 1) == 0);

    assert(rm_acquire(rm, HOLDER_TID, 1) == 0);
    assert(pthread_create(&thread, NULL, waiter, &args) == 0);

    //Wait (up to 2 seconds) until the waiter is blocked on the holder
    for (int i = 0; i < 200 && !edge_exists(wfg, WAITER_TID, HOLDER_TID); i++) {
        sleep_ms(10);
    }
    assert(edge_exists(wfg, WAITER_TID, HOLDER_TID));

    //No cycle, a single thread waiting on another is not a deadlock
    int path[MAX_THREADS + 1];
    int path_length = 0;
    assert(wfg_detect_cycle(wfg, path, &path_length, MAX_THREADS + 1) == 0);

    //Let the waiter in
    assert(rm_release(rm, HOLDER_TID, 1) == 0);
    assert(pthread_join(thread, NULL) == 0);

    assert(args.result == 0);
    assert(!edge_exists(wfg, WAITER_TID, HOLDER_TID));
    assert(rm->resources[0]->owner_thread_id == UNINITIALIZED_OWNER_ID);

    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);

    printf("[PASS] waiting_is_recorded\n");
}

//Growing the buffer while other threads are acquiring

static void* adder(void* arg) {
    ResourceManager* rm = (ResourceManager*)arg;

    for (int id = 100; id < 400; id++) {
        assert(rm_add_resource(rm, id) == 0);
    }

    return NULL;
}

static void* user(void* arg) {
    ResourceManager* rm = (ResourceManager*)arg;

    for (int i = 0; i < INCREMENTS_PER_THREAD; i++) {
        assert(rm_acquire(rm, 2, 1) == 0);
        assert(rm_release(rm, 2, 1) == 0);
    }

    return NULL;
}

static void test_growth_during_use(void) {
    ResourceManager* rm = rm_create(1, NULL, NULL);
    pthread_t add_thread;
    pthread_t use_thread;

    assert(rm != NULL);
    assert(rm_add_resource(rm, 1) == 0);

    assert(pthread_create(&use_thread, NULL, user, rm) == 0);
    assert(pthread_create(&add_thread, NULL, adder, rm) == 0);
    assert(pthread_join(use_thread, NULL) == 0);
    assert(pthread_join(add_thread, NULL) == 0);

    assert(rm->count == 301);
    assert(rm_destroy(rm) == 0);

    printf("[PASS] growth_during_use\n");
}

//A waiter under a waiting policy shows its edge, then succeeds once released
static void test_waiting_succeeds(const AllocationPolicy* policy, const char* label) {
    WaitForGraph* wfg = wfg_init();
    ResourceManager* rm = rm_create(0, policy, wfg);
    WaiterArgs args = { rm, -1 };
    pthread_t thread;

    assert(wfg != NULL);
    assert(rm != NULL);
    assert(rm_add_resource(rm, 1) == 0);

    assert(rm_acquire(rm, HOLDER_TID, 1) == 0);
    assert(pthread_create(&thread, NULL, waiter, &args) == 0);

    //Wait until the waiter is waiting on the holder
    for (int i = 0; i < 200 && !edge_exists(wfg, WAITER_TID, HOLDER_TID); i++) {
        sleep_ms(10);
    }
    assert(edge_exists(wfg, WAITER_TID, HOLDER_TID));

    int path[MAX_THREADS + 1];
    int path_length = 0;
    assert(wfg_detect_cycle(wfg, path, &path_length, MAX_THREADS + 1) == 0);

    assert(rm_release(rm, HOLDER_TID, 1) == 0);
    assert(pthread_join(thread, NULL) == 0);

    assert(args.result == 0);
    assert(!edge_exists(wfg, WAITER_TID, HOLDER_TID));
    assert(rm->resources[0]->owner_thread_id == UNINITIALIZED_OWNER_ID);

    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] %s\n", label);
}

//The try-lock waiter fails at once, long before the holder lets go
static void test_try_lock_waiter_fails_fast(void) {
    WaitForGraph* wfg = wfg_init();
    ResourceManager* rm = rm_create(0, &rm_try_lock_policy, wfg);
    WaiterArgs args = { rm, -1 };
    pthread_t thread;

    assert(wfg != NULL);
    assert(rm != NULL);
    assert(rm_add_resource(rm, 1) == 0);

    assert(rm_acquire(rm, HOLDER_TID, 1) == 0);
    assert(pthread_create(&thread, NULL, waiter, &args) == 0);

    //Join returns at once: nothing released it, so it never waited
    assert(pthread_join(thread, NULL) == 0);
    assert(args.result == EBUSY);
    assert(!edge_exists(wfg, WAITER_TID, HOLDER_TID));
    assert(rm->resources[0]->owner_thread_id == HOLDER_TID);

    assert(rm_release(rm, HOLDER_TID, 1) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] try_lock_waiter_fails_fast\n");
}

int main(void) {
    test_mutual_exclusion();
    test_waiting_is_recorded();
    test_growth_during_use();
    test_waiting_succeeds(&rm_hold_and_wait_policy, "hold_and_wait_waiting_succeeds");
    test_waiting_succeeds(&rm_no_preemption_policy, "no_preemption_waiting_succeeds");
    //bounded_retry is not exercised here: one rm_acquire is a single
    //non-blocking attempt and the worker drives the retries (retry_limit),
    //so a direct waiter neither waits nor shows a wait-for edge. That path
    //is covered by the worker and runner tests instead.
    test_try_lock_waiter_fails_fast();

    printf("All integration resource manager tests passed!\n");

    return 0;
}
