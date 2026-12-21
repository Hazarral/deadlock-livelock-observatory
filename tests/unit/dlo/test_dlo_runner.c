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

    static const char* r_names[] = {"R1", "R2", "R3", "R4"};
    static const char* t_names[] = {"T1", "T2", "T3", "T4"};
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
    assert(runner_run(s, &o, &r, true) == 0);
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
    assert(runner_run(s, &o, &r, true) == 0);
    assert(r.outcome == RUNNER_COMPLETED);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] contention_completes\n");
}

static void test_deadlock(void) {
    Scenario* s = make("no_preemption", 2, 2);
    add(s, INSTRUCTION_ACQUIRE, 0, 0, 0);
    add(s, INSTRUCTION_ACQUIRE, 1, 1, 0);
    add(s, INSTRUCTION_WORK, 0, -1, 50);
    add(s, INSTRUCTION_WORK, 1, -1, 50);
    add(s, INSTRUCTION_ACQUIRE, 0, 1, 0);
    add(s, INSTRUCTION_ACQUIRE, 1, 0, 0);

    RunnerOptions o = fast();
    RunnerResult r;
    assert(runner_run(s, &o, &r, true) == 0);
    assert(r.outcome == RUNNER_DEADLOCK);
    assert(r.cycle_length >= 2);
    assert(r.abandoned); //both threads are stuck in a lock, the engine cannot be freed
    assert(scenario_destroy(s) == 0);
    printf("[PASS] deadlock\n");
}

static void test_ordered_prevents_deadlock(void) {
    //NEGATIVE TEST: two threads grab the same two resources in opposite order.
    //With "blocking" this is a classic deadlock. With "ordered" it must NOT deadlock.
    Scenario* s = make("ordered", 2, 2);
    //T1: R1 then R2
    add(s, INSTRUCTION_ACQUIRE, 0, 0, 0);
    add(s, INSTRUCTION_WORK, 0, -1, 50);
    add(s, INSTRUCTION_ACQUIRE, 0, 1, 0);
    add(s, INSTRUCTION_RELEASE, 0, 1, 0);
    add(s, INSTRUCTION_RELEASE, 0, 0, 0);
    //T2: R2 then R1 (the wrong order, this is what causes deadlock)
    add(s, INSTRUCTION_ACQUIRE, 1, 1, 0);
    add(s, INSTRUCTION_WORK, 1, -1, 50);
    add(s, INSTRUCTION_ACQUIRE, 1, 0, 0);
    add(s, INSTRUCTION_RELEASE, 1, 0, 0);
    add(s, INSTRUCTION_RELEASE, 1, 1, 0);

    RunnerOptions o = fast();
    RunnerResult r;
    assert(runner_run(s, &o, &r, true) == 0);
    assert(r.outcome != RUNNER_DEADLOCK); //the rule refused the dangerous request
    assert(r.cycle_length == 0);          //no circle ever formed
    assert(!r.abandoned);                 //no thread was left stuck forever
    assert(scenario_destroy(s) == 0);
    printf("[PASS] ordered_prevents_deadlock (outcome: %s)\n", runner_outcome_name(r.outcome));
}

static void test_timeout_without_cycle(void) {
    //T1 never releases R1, T2 waits forever, but nobody waits in a circle
    Scenario* s = make(NULL, 1, 2);
    add(s, INSTRUCTION_ACQUIRE, 0, 0, 0);
    add(s, INSTRUCTION_ACQUIRE, 1, 0, 0);

    RunnerOptions o = fast();
    o.timeout_ms = 400;
    RunnerResult r;
    assert(runner_run(s, &o, &r, true) == 0);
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
    assert(runner_run(s, &o, &r, true) == 0);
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
    assert(runner_run(s, &o, &r, true) == 0);
    assert(r.outcome == RUNNER_COMPLETED);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] thread_without_instructions\n");
}

static void test_empty_scenario(void) {
    Scenario* s = make(NULL, 0, 0);
    RunnerResult r;
    assert(runner_run(s, NULL, &r, true) == 0);
    assert(r.outcome == RUNNER_COMPLETED);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] empty_scenario\n");
}

static void test_rejected_input(void) {
    RunnerResult r;
    RunnerOptions o = fast();

    assert(runner_run(NULL, &o, &r, true) == EINVAL);

    Scenario* s = make("no_such_policy", 1, 1);
    assert(runner_run(s, &o, &r, true) == EINVAL);
    assert(scenario_destroy(s) == 0);

    s = make(NULL, 1, 1);
    o.timeout_ms = 0;
    assert(runner_run(s, &o, &r, true) == EINVAL);
    assert(scenario_destroy(s) == 0);

    //More instructions for one thread than a task can hold
    s = make(NULL, 1, 1);
    for (int i = 0; i < MAX_TASK_OPS + 1; i++) add(s, INSTRUCTION_WORK, 0, -1, 1);
    o = fast();
    assert(runner_run(s, &o, &r, true) == E2BIG);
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
    assert(runner_run(s, &o, &r, true) == 0);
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

//thread holds its first resource long enough for the others to take theirs, then asks for more
static void hold_then_want(Scenario* s, int thread, int held, int wanted) {
    add(s, INSTRUCTION_ACQUIRE, thread, held, 0);
    add(s, INSTRUCTION_WORK, thread, -1, 50);
    add(s, INSTRUCTION_ACQUIRE, thread, wanted, 0);
    add(s, INSTRUCTION_RELEASE, thread, wanted, 0);
    add(s, INSTRUCTION_RELEASE, thread, held, 0);
}

static void test_recovers_three_thread_cycle(void) {
    Scenario* s = make(NULL, 4, 4);
    for (int t = 0; t < 3; t++) hold_then_want(s, t, t, (t + 1) % 3);
    add(s, INSTRUCTION_ACQUIRE, 3, 3, 0);
    add(s, INSTRUCTION_RELEASE, 3, 3, 0);

    FILE* f = tmpfile();
    assert(f != NULL);
    RunnerOptions o = fast();
    o.recover = true;
    o.trace = f;
    RunnerResult r;
    assert(runner_run(s, &o, &r, true) == 0);
    assert(r.outcome == RUNNER_RECOVERED);
    assert(r.victim_count == 1);
    assert(r.victims[0] == 2); //all hold one resource, so the last declared goes
    assert(r.cycle_length >= 3);
    assert(r.recovery_us >= 0);
    assert(!r.abandoned);

    char buffer[2048] = {0};
    rewind(f);
    size_t n = fread(buffer, 1, sizeof(buffer) - 1, f);
    buffer[n] = '\0';
    assert(strstr(buffer, "Cycle detected") != NULL);
    assert(strstr(buffer, "Recovery: cancelled T3") != NULL);
    fclose(f);

    assert(strcmp(runner_outcome_name(RUNNER_RECOVERED), "recovered") == 0);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] recovers_three_thread_cycle\n");
}

static void test_recovery_cancels_thread_holding_least(void) {
    //T2 is declared last but holds two resources, so T1 is the victim
    Scenario* s = make(NULL, 3, 2);
    hold_then_want(s, 0, 0, 1);
    add(s, INSTRUCTION_ACQUIRE, 1, 2, 0);
    hold_then_want(s, 1, 1, 0);
    add(s, INSTRUCTION_RELEASE, 1, 2, 0);

    RunnerOptions o = fast();
    o.recover = true;
    RunnerResult r;
    assert(runner_run(s, &o, &r, true) == 0);
    assert(r.outcome == RUNNER_RECOVERED);
    assert(r.victim_count == 1);
    assert(r.victims[0] == 0);
    assert(!r.abandoned);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] recovery_cancels_thread_holding_least\n");
}

static void test_recovers_two_separate_cycles(void) {
    Scenario* s = make(NULL, 4, 4);
    hold_then_want(s, 0, 0, 1);
    hold_then_want(s, 1, 1, 0);
    hold_then_want(s, 2, 2, 3);
    hold_then_want(s, 3, 3, 2);

    RunnerOptions o = fast();
    o.recover = true;
    RunnerResult r;
    assert(runner_run(s, &o, &r, true) == 0);
    assert(r.outcome == RUNNER_RECOVERED);
    assert(r.victim_count == 2);
    assert(r.victims[0] + r.victims[1] == 4); //T2 (id 1) and T4 (id 3)
    assert(!r.abandoned);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] recovers_two_separate_cycles\n");
}

static void test_recovery_on_without_deadlock(void) {
    Scenario* s = make(NULL, 1, 1);
    add(s, INSTRUCTION_ACQUIRE, 0, 0, 0);
    add(s, INSTRUCTION_RELEASE, 0, 0, 0);

    RunnerOptions o = fast();
    o.recover = true;
    RunnerResult r;
    assert(runner_run(s, &o, &r, true) == 0);
    assert(r.outcome == RUNNER_COMPLETED);
    assert(r.victim_count == 0);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] recovery_on_without_deadlock\n");
}

//---- Opt-in liveness options: starvation_bypasses, aging, recover_liveness ----

//Three threads in a circle under the Banker's algorithm: they wait (retry) but nobody starves
static Scenario* make_circular_avoidance(void) {
    Scenario* s = make("avoidance", 3, 3);
    for (int t = 0; t < 3; t++) {
        int first = t, second = (t + 1) % 3;
        add(s, INSTRUCTION_ACQUIRE, t, first, 0);
        add(s, INSTRUCTION_WORK, t, -1, 10);
        add(s, INSTRUCTION_ACQUIRE, t, second, 0);
        add(s, INSTRUCTION_WORK, t, -1, 10);
        add(s, INSTRUCTION_RELEASE, t, second, 0);
        add(s, INSTRUCTION_RELEASE, t, first, 0);
    }
    return s;
}

static void test_bypass_rule_removes_false_starvation(void) {
    //NEGATIVE TEST: retrying a lot is not starvation if nobody else takes the resource you want
    Scenario* s = make_circular_avoidance();
    RunnerOptions o = fast();
    o.starvation_bypasses = 5;
    RunnerResult r;
    assert(runner_run(s, &o, &r, true) == 0);
    assert(r.outcome == RUNNER_COMPLETED);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] bypass_rule_removes_false_starvation\n");
}

//T1..T3 take R1 again and again under bounded retry, T4 asks a little later
static Scenario* make_retry_starvation(void) {
    Scenario* s = make("bounded_retry", 1, 4);
    for (int t = 0; t < 3; t++) {
        for (int round = 0; round < 5; round++) {
            add(s, INSTRUCTION_ACQUIRE, t, 0, 0);
            add(s, INSTRUCTION_WORK, t, -1, 5);
            add(s, INSTRUCTION_RELEASE, t, 0, 0);
        }
    }
    add(s, INSTRUCTION_WAIT, 3, -1, 3);
    add(s, INSTRUCTION_ACQUIRE, 3, 0, 0);
    add(s, INSTRUCTION_WORK, 3, -1, 1);
    add(s, INSTRUCTION_RELEASE, 3, 0, 0);
    return s;
}

static void test_bypass_rule_still_finds_starvation(void) {
    Scenario* s = make_retry_starvation();
    RunnerOptions o = fast();
    o.starvation_bypasses = 5;
    RunnerResult r;
    assert(runner_run(s, &o, &r, true) == 0);
    assert(r.outcome == RUNNER_STARVATION);
    //All four threads retry here, so the competitors also pass each other over:
    //which of them is reported can vary, as with the original rule
    assert(r.starved_thread >= 0 && r.starved_thread < 4);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] bypass_rule_still_finds_starvation\n");
}

static void test_aging_prevents_starvation(void) {
    Scenario* s = make_retry_starvation();
    RunnerOptions o = fast();
    o.aging = true;
    RunnerResult r;
    assert(runner_run(s, &o, &r, true) == 0);
    assert(r.outcome == RUNNER_COMPLETED);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] aging_prevents_starvation\n");
}

static void test_recovers_from_starvation_with_aging(void) {
    Scenario* s = make_retry_starvation();
    RunnerOptions o = fast();
    o.recover_liveness = true;
    RunnerResult r;
    assert(runner_run(s, &o, &r, true) == 0);
    assert(r.outcome == RUNNER_RECOVERED);
    assert(r.aging_recovery);
    assert(r.victim_count == 0); //nobody had to be cancelled
    assert(scenario_destroy(s) == 0);
    printf("[PASS] recovers_from_starvation_with_aging\n");
}

//Opposite order under bounded retry: both keep retrying while holding, nobody progresses
static Scenario* make_livelock(void) {
    Scenario* s = make("bounded_retry", 2, 2);
    add(s, INSTRUCTION_ACQUIRE, 0, 0, 0);
    add(s, INSTRUCTION_WORK, 0, -1, 10);
    add(s, INSTRUCTION_ACQUIRE, 0, 1, 0);
    add(s, INSTRUCTION_RELEASE, 0, 1, 0);
    add(s, INSTRUCTION_RELEASE, 0, 0, 0);
    add(s, INSTRUCTION_ACQUIRE, 1, 1, 0);
    add(s, INSTRUCTION_WORK, 1, -1, 10);
    add(s, INSTRUCTION_ACQUIRE, 1, 0, 0);
    add(s, INSTRUCTION_RELEASE, 1, 0, 0);
    add(s, INSTRUCTION_RELEASE, 1, 1, 0);
    return s;
}

static void test_livelock_without_recovery_is_unchanged(void) {
    Scenario* s = make_livelock();
    RunnerOptions o = fast();
    o.recover = true; //deadlock recovery alone does not touch a livelock
    RunnerResult r;
    assert(runner_run(s, &o, &r, true) == 0);
    assert(r.outcome == RUNNER_LIVELOCK);
    assert(r.victim_count == 0);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] livelock_without_recovery_is_unchanged\n");
}

static void test_recovers_from_livelock(void) {
    Scenario* s = make_livelock();
    RunnerOptions o = fast();
    o.recover_liveness = true;
    RunnerResult r;
    assert(runner_run(s, &o, &r, true) == 0);
    assert(r.outcome == RUNNER_RECOVERED);
    assert(r.victim_count == 1); //one thread was terminated, the other one finished
    assert(r.tasks_completed == 1);
    assert(scenario_destroy(s) == 0);
    printf("[PASS] recovers_from_livelock\n");
}

int main(void) {
    test_recovers_three_thread_cycle();
    test_recovery_cancels_thread_holding_least();
    test_recovers_two_separate_cycles();
    test_recovery_on_without_deadlock();
    test_completed();
    test_contention_completes();
    test_deadlock();
    test_ordered_prevents_deadlock();
    test_bypass_rule_removes_false_starvation();
    test_bypass_rule_still_finds_starvation();
    test_aging_prevents_starvation();
    test_recovers_from_starvation_with_aging();
    test_livelock_without_recovery_is_unchanged();
    test_recovers_from_livelock();
    test_timeout_without_cycle();
    test_error_release_not_held();
    test_thread_without_instructions();
    test_empty_scenario();
    test_rejected_input();
    test_trace_and_names();
    test_ordered_prevents_deadlock();
    printf("All runner tests passed\n");
    return 0;
}
