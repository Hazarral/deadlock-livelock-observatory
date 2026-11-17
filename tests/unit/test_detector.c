#include <assert.h>
#include <errno.h>
#include <stdio.h>

#include <constants.h>
#include <detector.h>
#include <wfg.h>
#include <worker.h>

static void test_init_destroy(void) {
    WaitForGraph* wfg = wfg_init();
    Detector* d = detector_init(wfg);

    assert(d != NULL);
    for (int i = 0; i < MAX_THREADS; i++) {
        assert(d->waiting_polls[i] == 0);       // counters must start at zero
    }

    assert(detector_destroy(d) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] init_destroy\n");
}

static void test_null_arguments(void) {
    assert(detector_init(NULL) == NULL);
    assert(detector_destroy(NULL) == EINVAL);
    assert(detector_detect_livelock(NULL, 5) == 0);
    printf("[PASS] null_arguments\n");
}

// deadlock

static void test_deadlock_none(void) {
    WaitForGraph* wfg = wfg_init();
    Detector* d = detector_init(wfg);
    int path[MAX_THREADS + 1], len = 0;

    assert(wfg_add_dependency(wfg, 0, 1) == 0);   // 0 waits for 1
    assert(wfg_add_dependency(wfg, 1, 2) == 0);   // 1 waits for 2 (a chain, not a loop)

    assert(detector_detect_deadlock(d, path, &len, MAX_THREADS + 1) == 0);

    detector_destroy(d);
    wfg_destroy(wfg);
    printf("[PASS] deadlock_none\n");
}

static void test_deadlock_cycle(void) {
    WaitForGraph* wfg = wfg_init();
    Detector* d = detector_init(wfg);
    int path[MAX_THREADS + 1], len = 0;

    assert(wfg_add_dependency(wfg, 0, 1) == 0);
    assert(wfg_add_dependency(wfg, 1, 2) == 0);
    assert(wfg_add_dependency(wfg, 2, 0) == 0);   // closes the loop

    assert(detector_detect_deadlock(d, path, &len, MAX_THREADS + 1) == EDEADLK);
    assert(len == 4);                             // 3 threads + the repeated first one
    assert(path[0] == path[len - 1]);

    detector_destroy(d);
    wfg_destroy(wfg);
    printf("[PASS] deadlock_cycle\n");
}

// livelock

static void test_livelock_detected(void) {
    Worker w = {0};
    w.retry = 50; w.yield = 50; w.has_made_progress = false;
    assert(detector_detect_livelock(&w, 20) == 1);
    printf("[PASS] livelock_detected\n");
}

static void test_livelock_below_threshold(void) {
    Worker w = {0};
    w.retry = 5; w.yield = 5;
    assert(detector_detect_livelock(&w, 20) == 0);
    printf("[PASS] livelock_below_threshold\n");
}

static void test_livelock_not_when_progressing(void) {
    Worker w = {0};
    w.retry = 50; w.yield = 50; w.has_made_progress = true;   // finished a task
    assert(detector_detect_livelock(&w, 20) == 0);
    printf("[PASS] livelock_not_when_progressing\n");
}

static void test_livelock_not_when_recovered(void) {
    Worker w = {0};
    w.retry = 50;      // failed a lot in the past
    w.yield = 0;       // but the last acquire succeeded (worker.c resets yield)
    assert(detector_detect_livelock(&w, 20) == 0);
    printf("[PASS] livelock_not_when_recovered\n");
}

// starvation

static void test_starvation_after_threshold(void) {
    WaitForGraph* wfg = wfg_init();
    Detector* d = detector_init(wfg);
    int starved[MAX_THREADS];

    assert(wfg_add_dependency(wfg, 1, 2) == 0);   // thread 1 waits for thread 2

    assert(detector_detect_starvation(d, 3, starved, MAX_THREADS) == 0);  // poll 1
    assert(detector_detect_starvation(d, 3, starved, MAX_THREADS) == 0);  // poll 2
    assert(detector_detect_starvation(d, 3, starved, MAX_THREADS) == 1);  // poll 3
    assert(starved[0] == 1);

    detector_destroy(d);
    wfg_destroy(wfg);
    printf("[PASS] starvation_after_threshold\n");
}

static void test_starvation_streak_resets(void) {
    WaitForGraph* wfg = wfg_init();
    Detector* d = detector_init(wfg);
    int starved[MAX_THREADS];

    assert(wfg_add_dependency(wfg, 1, 2) == 0);
    detector_detect_starvation(d, 3, starved, MAX_THREADS);
    detector_detect_starvation(d, 3, starved, MAX_THREADS);
    assert(d->waiting_polls[1] == 2);

    assert(wfg_clear(wfg, 1) == 0);               // thread 1 got its resource
    assert(detector_detect_starvation(d, 3, starved, MAX_THREADS) == 0);
    assert(d->waiting_polls[1] == 0);             // streak broken

    detector_destroy(d);
    wfg_destroy(wfg);
    printf("[PASS] starvation_streak_resets\n");
}

static void test_starvation_respects_capacity(void) {
    WaitForGraph* wfg = wfg_init();
    Detector* d = detector_init(wfg);
    int starved[2];

    for (int t = 0; t < 4; t++) {
        assert(wfg_add_dependency(wfg, t, 5) == 0);   // 4 threads waiting
    }
    assert(detector_detect_starvation(d, 1, starved, 2) == 2);   // never writes past 2

    detector_destroy(d);
    wfg_destroy(wfg);
    printf("[PASS] starvation_respects_capacity\n");
}

int main(void) {
    test_init_destroy();
    test_null_arguments();
    test_deadlock_none();
    test_deadlock_cycle();
    test_livelock_detected();
    test_livelock_below_threshold();
    test_livelock_not_when_progressing();
    test_livelock_not_when_recovered();
    test_starvation_after_threshold();
    test_starvation_streak_resets();
    test_starvation_respects_capacity();

    printf("=========================\n");
    printf("All tests passed successfully!\n");
    return 0;
}