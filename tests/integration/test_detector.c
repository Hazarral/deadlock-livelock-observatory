//nanosleep is POSIX, and CMAKE_C_EXTENSIONS is OFF
#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <time.h>

#include "constants.h"
#include "detector.h"
#include "resource_manager.h"
#include "worker.h"
#include "workload_generator.h"
#include "wfg.h"

static void sleep_ms(long ms) {
    struct timespec ts = { 0, ms * 1000000L };
    nanosleep(&ts, NULL);
}

typedef struct {
    ResourceManager* rm;
    int tid;
    int rid;
    int result;
} AcquireArgs;

static void* acquire_then_release(void* arg) {
    AcquireArgs* a = (AcquireArgs*)arg;
    a->result = rm_acquire(a->rm, a->tid, a->rid);
    if (a->result == 0) {
        a->result = rm_release(a->rm, a->tid, a->rid);
    }
    return NULL;
}

// a real blocked thread is reported as starving, and cleared once it gets the resource
static void test_starvation_real_waiter(void) {
    WaitForGraph* wfg = wfg_init();
    ResourceManager* rm = rm_create(0, NULL, wfg);
    Detector* d = detector_init(wfg);
    AcquireArgs args = { rm, 1, 0, -1 };
    pthread_t t;
    int starved[MAX_THREADS];
    int found = 0;

    assert(rm != NULL && d != NULL);
    assert(rm_add_resource(rm, 0) == 0);

    assert(rm_acquire(rm, 0, 0) == 0);                        // thread 0 holds it
    assert(pthread_create(&t, NULL, acquire_then_release, &args) == 0);

    // poll until thread 1 has been blocked for 5 polls in a row (max about 3 s)
    for (int i = 0; i < 300 && found == 0; i++) {
        sleep_ms(10);
        found = detector_detect_starvation(d, 5, starved, MAX_THREADS);
    }
    assert(found == 1);
    assert(starved[0] == 1);

    assert(rm_release(rm, 0, 0) == 0);                        // let it through
    assert(pthread_join(t, NULL) == 0);
    assert(args.result == 0);

    assert(detector_detect_starvation(d, 5, starved, MAX_THREADS) == 0);
    assert(d->waiting_polls[1] == 0);                         // streak cleared

    assert(detector_destroy(d) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] starvation_real_waiter\n");
}

// heavy contention on one resource must never look like a deadlock, false positive ignored
static void test_no_false_deadlock_under_load(void) {
    WaitForGraph* wfg = wfg_init();
    ResourceManager* rm = rm_create(0, NULL, wfg);
    WorkloadGenerator* wg = NULL;
    Detector* d = detector_init(wfg);
    Worker* workers[WG_ACTIVE_THREADS];
    int path[MAX_THREADS + 1], len = 0;

    assert(rm != NULL && d != NULL);
    assert(rm_add_resource(rm, WG_SHARED_RESOURCE) == 0);
    wg = wg_init(rm);
    assert(wg != NULL);
    assert(wg_generate_high_traffic(wg) == 0);

    for (int i = 0; i < WG_ACTIVE_THREADS; i++) {
        workers[i] = worker_init(i, wg);
        assert(workers[i] != NULL);
        assert(worker_start(workers[i]) == 0);
    }

    for (int i = 0; i < 50; i++) {                            // about 0.5 s of polling
        assert(detector_detect_deadlock(d, path, &len, MAX_THREADS + 1) == 0);
        sleep_ms(10);
    }

    for (int i = 0; i < WG_ACTIVE_THREADS; i++) {
        assert(worker_destroy(workers[i]) == 0);              // stops, joins, frees
    }
    assert(wg_destroy(wg) == 0);
    assert(detector_destroy(d) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] no_false_deadlock_under_load\n");
}

// livelock
static int always_busy(ResourceManager* rm, int tid, int rid) {
    (void)rm; (void)tid; (void)rid;
    return EBUSY;
}
static const AllocationPolicy busy_policy = { always_busy, always_busy, 0 };

typedef struct { ResourceManager* rm; Worker* w; } SpinArgs;

static void* spinner(void* arg) {
    SpinArgs* s = (SpinArgs*)arg;
    while (s->w->running) {
        if (rm_acquire(s->rm, s->w->thread_id, 0) != 0) {
            s->w->retry++;
            s->w->yield++;
        }
        sleep_ms(1);
    }
    return NULL;
}

static void test_livelock_spinning_worker(void) {
    WaitForGraph* wfg = wfg_init();
    ResourceManager* rm = rm_create(0, &busy_policy, wfg);
    Worker w = {0};
    SpinArgs s = { rm, &w };
    pthread_t t;

    assert(rm != NULL);
    w.thread_id = 0;
    w.running = true;
    assert(pthread_create(&t, NULL, spinner, &s) == 0);

    for (int i = 0; i < 300 && w.retry < 20; i++) {           // wait for it to spin
        sleep_ms(10);
    }
    assert(detector_detect_livelock(&w, 20) == 1);

    w.has_made_progress = true;                               // it finally completes a task
    assert(detector_detect_livelock(&w, 20) == 0);

    w.running = false;
    assert(pthread_join(t, NULL) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] livelock_spinning_worker\n");
}

// deadlock
/* an actual deadlock where two threads each hold one resource and request the other's
   the blocked threads can never finish, so they are detached and never joined */
static AcquireArgs dl_args[2];

static void* request_and_block(void* arg) {
    AcquireArgs* a = (AcquireArgs*)arg;
    a->result = rm_acquire(a->rm, a->tid, a->rid);            // never returns
    return NULL;
}

static void test_real_deadlock(void) {
    WaitForGraph* wfg = wfg_init();
    ResourceManager* rm = rm_create(0, NULL, wfg);
    Detector* d = detector_init(wfg);
    pthread_t t0, t1;
    int path[MAX_THREADS + 1], len = 0, rc = 0;

    assert(rm != NULL && d != NULL);
    assert(rm_add_resource(rm, 0) == 0);
    assert(rm_add_resource(rm, 1) == 0);

    assert(rm_acquire(rm, 0, 0) == 0);                        // thread 0 holds r0
    assert(rm_acquire(rm, 1, 1) == 0);                        // thread 1 holds r1

    dl_args[0] = (AcquireArgs){ rm, 0, 1, -1 };               // thread 0 wants r1
    dl_args[1] = (AcquireArgs){ rm, 1, 0, -1 };               // thread 1 wants r0
    assert(pthread_create(&t0, NULL, request_and_block, &dl_args[0]) == 0);
    assert(pthread_create(&t1, NULL, request_and_block, &dl_args[1]) == 0);
    pthread_detach(t0);
    pthread_detach(t1);

    for (int i = 0; i < 300 && rc != EDEADLK; i++) {          // up to about 3 s
        sleep_ms(10);
        rc = detector_detect_deadlock(d, path, &len, MAX_THREADS + 1);
    }
    assert(rc == EDEADLK);
    assert(len == 3);                                         // e.g. 0 -> 1 -> 0
    assert(path[0] == path[len - 1]);

    // no cleanup on purpose: the blocked threads still use rm and wfg
    printf("[PASS] real_deadlock\n");
}

int main(void) {
    test_starvation_real_waiter();
    test_no_false_deadlock_under_load();
    test_livelock_spinning_worker();
    test_real_deadlock();            // must stay last

    printf("=========================\n");
    printf("All tests passed successfully!\n");
    return 0;
}