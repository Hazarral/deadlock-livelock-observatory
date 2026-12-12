#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "dlo/dlo_runner.h"
#include "workload_generator.h"

//Scenarios are built by hand here, so the runner is tested without the lexer and parser

static Scenario* make(const char* policy, int resources, int threads) {
    Scenario* s = scenario_create();
    assert(s != NULL);
    if (policy != NULL) assert(scenario_set_policy(s, policy, strlen(policy)) == 0);

    static const char* r_names[] = {"R1", "R2", "R3"};
    static const char* t_names[] = {"T1", "T2", "T3"};
    for (int i = 0; i < resources; i++) assert(scenario_add_resource(s, r_names[i], 2) == 0);
    for (int i = 0; i < threads; i++) assert(scenario_add_thread(s, t_names[i], 2) == 0);
    return s;
}

static void add(Scenario* s, InstructionType type, int thread, int resource, int duration) {
    Instruction ins = { type, thread, resource, duration, 1 };
    assert(scenario_add_instruction(s, ins) == 0);
}

static RunnerOptions fast(void) {
    RunnerOptions o = runner_default_options();
    o.timeout_ms = 1500;
    return o;
}

static void test_completed(void) {
    Scenario* s = make("hold_and_wait", 2, 2);
    add(s, INSTRUCTION_ACQUIRE, 0, 0, 0);
    add(s, INSTRUCTION_WORK, 0, -1, 5);
    add(s, INSTRUCTION_RELEASE, 0, 0, 0);
    add(s, INSTRUCTION_ACQUIRE, 1, 1, 0);
    add(s, INSTRUCTION_WAIT, 1, -1, 5);
    add(s, INSTRUCTION_RELEASE, 1, 1, 0);

    RunnerOptions o = fast();
    RunnerResult r;
    assert(runner_run(s, &o, &r) == 0);
    assert(r.outcome == RUNNER_COMPLETED);
    assert(!r.abandoned);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] completed\n");
}

static void test_contention_completes(void) {
    //Both threads want R1, one waits for the other, nobody deadlocks
    Scenario* s = make(NULL, 1, 2);
    for (int t = 0; t < 2; t++) {
        add(s, INSTRUCTION_ACQUIRE, t, 0, 0);
        add(s, INSTRUCTION_WORK, t, -1, 10);
        add(s, INSTRUCTION_RELEASE, t, 0, 0);
    }

    RunnerOptions o = fast();
    RunnerResult r;
    assert(runner_run(s, &o, &r) == 0);
    assert(r.outcome == RUNNER_COMPLETED);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] contention_completes\n");
}

static void expect_deadlock(const char* policy) {
    Scenario* s = make(policy, 2, 2);
    add(s, INSTRUCTION_ACQUIRE, 0, 0, 0);
    add(s, INSTRUCTION_ACQUIRE, 1, 1, 0);
    add(s, INSTRUCTION_WORK, 0, -1, 50);
    add(s, INSTRUCTION_WORK, 1, -1, 50);
    add(s, INSTRUCTION_ACQUIRE, 0, 1, 0);
    add(s, INSTRUCTION_ACQUIRE, 1, 0, 0);

    RunnerOptions o = fast();
    RunnerResult r;
    assert(runner_run(s, &o, &r) == 0);
    assert(r.outcome == RUNNER_DEADLOCK);
    assert(r.cycle_length >= 2);
    assert(r.abandoned); //both threads are stuck waiting, the engine cannot be freed
    assert(scenario_destroy(s) == 0);
}

static void test_deadlock(void) {
    expect_deadlock("no_preemption");
    printf("[PASS] deadlock\n");
}

//The indefinite-wait policies are all susceptible to the same deadlock:
//blocking sleeps in the lock, hold_and_wait polls, no_preemption timed-waits
static void test_indefinite_policies_deadlock(void) {
    expect_deadlock("blocking");
    expect_deadlock("hold_and_wait");
    printf("[PASS] indefinite_policies_deadlock\n");
}

static void test_all_policy_names_accepted(void) {
    //Every registered name runs, including bounded_retry from the .dlo files
    static const char* names[] = {
        "blocking", "hold_and_wait", "no_preemption",
        "try_lock", "non_blocking", "bounded_retry", "timeout"
    };

    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        Scenario* s = make(names[i], 1, 1);
        add(s, INSTRUCTION_ACQUIRE, 0, 0, 0);
        add(s, INSTRUCTION_WORK, 0, -1, 5);
        add(s, INSTRUCTION_RELEASE, 0, 0, 0);

        RunnerOptions o = fast();
        RunnerResult r;
        assert(runner_run(s, &o, &r) == 0);
        assert(r.outcome == RUNNER_COMPLETED);
        assert(!r.abandoned);
        assert(scenario_destroy(s) == 0);
    }
    printf("[PASS] all_policy_names_accepted\n");
}

static void test_bounded_retry_contention_completes(void) {
    //One waiter retries until the short holder releases, inside its bound.
    //The holder work is 2 units (about 2 ms): the bound is the worker retry
    //budget (RM_BOUNDED_RETRY_LIMIT attempts, sleeping 1 ms every 1000
    //attempts, so at least about 10 ms of retries), which a 10-unit holder
    //would race right at the edge of.
    Scenario* s = make("bounded_retry", 1, 2);
    for (int t = 0; t < 2; t++) {
        add(s, INSTRUCTION_ACQUIRE, t, 0, 0);
        add(s, INSTRUCTION_WORK, t, -1, 2);
        add(s, INSTRUCTION_RELEASE, t, 0, 0);
    }

    RunnerOptions o = fast();
    RunnerResult r;
    assert(runner_run(s, &o, &r) == 0);
    assert(r.outcome == RUNNER_COMPLETED);
    assert(!r.abandoned);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] bounded_retry_contention_completes\n");
}

static void test_timeout_without_cycle(void) {
    //T1 never releases R1, T2 waits forever, but nobody waits in a circle
    Scenario* s = make(NULL, 1, 2);
    add(s, INSTRUCTION_ACQUIRE, 0, 0, 0);
    add(s, INSTRUCTION_ACQUIRE, 1, 0, 0);

    RunnerOptions o = fast();
    o.timeout_ms = 400;
    RunnerResult r;
    assert(runner_run(s, &o, &r) == 0);
    assert(r.outcome == RUNNER_TIMEOUT);
    assert(r.abandoned);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] timeout_without_cycle\n");
}

static void test_error_release_not_held(void) {
    Scenario* s = make(NULL, 1, 1);
    add(s, INSTRUCTION_RELEASE, 0, 0, 0);

    RunnerOptions o = fast();
    RunnerResult r;
    assert(runner_run(s, &o, &r) == 0);
    assert(r.outcome == RUNNER_ERROR);
    assert(!r.abandoned);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] error_release_not_held\n");
}

static void test_thread_without_instructions(void) {
    Scenario* s = make(NULL, 1, 2);
    add(s, INSTRUCTION_ACQUIRE, 1, 0, 0);
    add(s, INSTRUCTION_RELEASE, 1, 0, 0);

    RunnerOptions o = fast();
    RunnerResult r;
    assert(runner_run(s, &o, &r) == 0);
    assert(r.outcome == RUNNER_COMPLETED);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] thread_without_instructions\n");
}

static void test_empty_scenario(void) {
    Scenario* s = make(NULL, 0, 0);
    RunnerResult r;
    assert(runner_run(s, NULL, &r) == 0);
    assert(r.outcome == RUNNER_COMPLETED);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] empty_scenario\n");
}

static void test_rejected_input(void) {
    RunnerResult r;
    RunnerOptions o = fast();

    assert(runner_run(NULL, &o, &r) == EINVAL);

    Scenario* s = make("no_such_policy", 1, 1);
    assert(runner_run(s, &o, &r) == EINVAL);
    assert(scenario_destroy(s) == 0);

    s = make(NULL, 1, 1);
    o.timeout_ms = 0;
    assert(runner_run(s, &o, &r) == EINVAL);
    assert(scenario_destroy(s) == 0);

    //More instructions for one thread than a task can hold
    s = make(NULL, 1, 1);
    for (int i = 0; i < MAX_TASK_OPS + 1; i++) add(s, INSTRUCTION_WORK, 0, -1, 1);
    o = fast();
    assert(runner_run(s, &o, &r) == E2BIG);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] rejected_input\n");
}

static void test_trace_and_names(void) {
    Scenario* s = make(NULL, 1, 1);
    add(s, INSTRUCTION_WORK, 0, -1, 1);

    char buffer[512] = {0};
    FILE* f = tmpfile();
    assert(f != NULL);
    RunnerOptions o = fast();
    o.trace = f;
    RunnerResult r;
    assert(runner_run(s, &o, &r) == 0);
    rewind(f);
    size_t n = fread(buffer, 1, sizeof(buffer) - 1, f);
    buffer[n] = '\0';
    assert(strstr(buffer, "[TRACE]") != NULL);
    assert(strstr(buffer, "completed") != NULL);
    fclose(f);

    assert(strcmp(runner_outcome_name(RUNNER_DEADLOCK), "deadlock") == 0);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] trace_and_names\n");
}

int main(void) {
    test_completed();
    test_contention_completes();
    test_deadlock();
    test_indefinite_policies_deadlock();
    test_all_policy_names_accepted();
    test_bounded_retry_contention_completes();
    test_timeout_without_cycle();
    test_error_release_not_held();
    test_thread_without_instructions();
    test_empty_scenario();
    test_rejected_input();
    test_trace_and_names();
    printf("All runner tests passed\n");
    return 0;
}
