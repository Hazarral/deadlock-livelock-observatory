#define _POSIX_C_SOURCE 200809L
#include "dlo/dlo_runner.h"

#include <errno.h>
#include <string.h>
#include <time.h>

#include "detector.h"
#include "recovery.h"
#include "resource_manager.h"
#include "wfg.h"
#include "worker.h"
#include "workload_generator.h"
#include "obs_log.h"

//How long stopped workers get to leave before the engine is declared stuck
#define RUNNER_STOP_GRACE_MS 200
//A cycle must be seen on this many polls in a row before it counts as a deadlock
//The wait-for graph can briefly hold a stale edge, a real deadlock never goes away
#define RUNNER_DEADLOCK_CONFIRMATIONS 2
#define RUNNER_LIVELOCK_IDLE_POLLS 3
#define RUNNER_STARVATION_POLLS 2

//Policy registry: maps the name written in the .dlo file to a policy
//Only the blocking policy exists so far, new policies are added here
typedef struct PolicyEntry {
    const char* name;
    const AllocationPolicy* policy;
} PolicyEntry;

static const PolicyEntry policy_registry[] = {
    { "blocking",      &rm_blocking_policy },
    { "hold_and_wait", &rm_blocking_policy },
    { "no_preemption", &rm_blocking_policy },
    { "prevention",    &rm_prevention_policy },
    { "avoidance",     &rm_avoidance_policy },
    { "ordered",       &rm_ordered_policy },
    { "nonblocking",   &rm_nonblocking_policy },
    { "bounded_retry", &rm_bounded_retry_policy }
};

typedef struct Engine {
    WaitForGraph* wfg;
    ResourceManager* rm;
    WorkloadGenerator* wg;
    Detector* detector;
    RecoveryEngine* recovery;
    Worker* workers[MAX_THREADS];
    int worker_count;
} Engine;

static long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static long now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000000L + ts.tv_nsec / 1000L;
}

static void sleep_ms(int ms) {
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}

static const AllocationPolicy* find_policy(const char* name) {
    if (name == NULL) {
        return &rm_blocking_policy;
    }

    for (size_t i = 0; i < sizeof(policy_registry) / sizeof(policy_registry[0]); i++) {
        if (strcmp(policy_registry[i].name, name) == 0) {
            return policy_registry[i].policy;
        }
    }
    return NULL;
}

// checks everything the engine would otherwise trip over, so nothing starts on a bad scenario
static int validate(const Scenario* scenario, int ops_per_thread[MAX_THREADS]) {
    if (scenario->thread_count > MAX_THREADS) {
        return E2BIG;
    }

    for (size_t i = 0; i < scenario->instruction_count; i++) {
        const Instruction* ins = &scenario->instructions[i];

        if (ins->thread_id < 0 || (size_t)ins->thread_id >= scenario->thread_count) {
            return EINVAL;
        }

        if ((ins->type == INSTRUCTION_ACQUIRE || ins->type == INSTRUCTION_RELEASE) &&
            (ins->resource_id < 0 || (size_t)ins->resource_id >= scenario->resource_count)) {
            return EINVAL;
        }

        if (++ops_per_thread[ins->thread_id] > MAX_TASK_OPS) {
            return E2BIG;
        }
    }

    return 0;
}

// waiting is the same as working with no holding anything new
static TaskOp translate(const Instruction* ins) {
    TaskOp op;
    op.resource_id = ins->resource_id;
    op.work_units = 0;

    switch (ins->type) {
        case INSTRUCTION_ACQUIRE:
            op.type = OP_ACQUIRE;
            break;
        case INSTRUCTION_RELEASE:
            op.type = OP_RELEASE;
            break;
        case INSTRUCTION_WORK:
        case INSTRUCTION_WAIT:
        default:
            op.type = OP_WORK;
            op.work_units = ins->duration;
            break;
    }
    return op;
}

static void fill_workload(WorkloadGenerator* wg, const Scenario* scenario) {
    wg->task_count = 0;

    for (size_t t = 0; t < scenario->thread_count; t++) {
        WorkloadTask* task = &wg->tasks[wg->task_count];
        task->thread_id = (int)t;
        task->consumed = false;
        task->op_count = 0;

        for (size_t i = 0; i < scenario->instruction_count; i++) {
            const Instruction* ins = &scenario->instructions[i];
            if ((size_t)ins->thread_id == t) {
                task->ops[task->op_count++] = translate(ins);
            }
        }

        if (task->op_count > 0) {
            wg->task_count++;
        }
    }
}

static void engine_destroy(Engine* e) {
    for (int i = 0; i < e->worker_count; i++) {
        worker_destroy(e->workers[i]); //joins the thread
    }
    if (e->recovery != NULL) recovery_destroy(e->recovery);
    if (e->detector != NULL) detector_destroy(e->detector);
    if (e->wg != NULL) wg_destroy(e->wg);
    //rm_destroy reports resources that are still locked, for example by a thread that finished
    //without releasing, it still frees everything else so the error is not interesting here
    if (e->rm != NULL) (void)rm_destroy(e->rm);
    if (e->wfg != NULL) wfg_destroy(e->wfg);
}

// builds the engine, no thread is started, so a failure can simply destroy what exists
static int engine_build(Engine* e, const Scenario* scenario, const AllocationPolicy* policy, bool detection_enabled) {
    memset(e, 0, sizeof(*e));
    int err = 0;

    e->wfg = wfg_init();
    if (e->wfg == NULL) {
        err = ENOMEM;
        goto fail;
    }

    e->rm = rm_create(scenario->resource_count, policy, e->wfg);
    if (e->rm == NULL) { 
        err = ENOMEM; 
        goto fail; 
    }

    for (size_t r = 0; r < scenario->resource_count; r++) {
        err = rm_add_resource(e->rm, (int)r);
        if (err != 0) goto fail;
    }

    e->wg = wg_init(e->rm);
    if (e->wg == NULL) { 
        err = ENOMEM; 
        goto fail; 
    }
    
    fill_workload(e->wg, scenario);

    if (detection_enabled) {
        e->detector = detector_init(e->wfg);

        if (e->detector == NULL) {
            err = ENOMEM;
            goto fail;
        }
    }

    e->recovery = recovery_init(e->rm);
    if (e->recovery == NULL) {
        err = ENOMEM;
        goto fail;
    }

    for (int t = 0; t < (int)scenario->thread_count; t++) {
        bool has_task = false;
        for (int i = 0; i < e->wg->task_count; i++) {
            if (e->wg->tasks[i].thread_id == t) has_task = true;
        }
        if (!has_task) continue;

        e->workers[e->worker_count] = worker_init(t, e->wg);
        if (e->workers[e->worker_count] == NULL) { err = ENOMEM; goto fail; }
        e->worker_count++;
    }
    return 0;

fail:
    engine_destroy(e);
    return err;
}

static bool worker_settled(const Worker* w) {
    return w->finished || !w->started;
}

static bool all_settled(const Engine* e) {
    for (int i = 0; i < e->worker_count; i++) {
        if (!worker_settled(e->workers[i])) return false;
    }
    return true;
}

static bool any_failed(const Engine* e) {
    for (int i = 0; i < e->worker_count; i++) {
        const Worker* w = e->workers[i];
        //a cancelled victim stopping early is the recovery working, not a failure
        if (w->finished && !w->has_made_progress && !rm_is_cancelled(e->rm, w->thread_id)) {
            return true;
        }
    }
    return false;
}

// true if all are gone and the engine was destroyed
// false if some are stuck, a thread blocked in pthread_mutex_lock cannot be interrupted
// or joined, so freeing the engine under it would be a use-after-free
static bool engine_shutdown(Engine* e) {
    for (int i = 0; i < e->worker_count; i++) {
        worker_stop(e->workers[i]);
    }

    for (int waited = 0; waited < RUNNER_STOP_GRACE_MS && !all_settled(e); waited += 10) {
        sleep_ms(10);
    }

    if (!all_settled(e)) {
        return false;
    }

    engine_destroy(e);
    return true;
}

//When did the problem start? The LAST of the involved threads to start waiting
//is the moment the trap closed (the last link of a deadlock circle, the last thread to get stuck)
static long problem_start_ms(const Engine* e, const int* thread_ids, int count) {
    long latest = 0;
    for (int k = 0; k < count; k++) {
        for (int i = 0; i < e->worker_count; i++) {
            const Worker* w = e->workers[i];
            if (w->thread_id == thread_ids[k] && w->wait_since_ms > latest) {
                latest = w->wait_since_ms;
            }
        }
    }
    return latest;
}

static void trace_cycle(FILE* out, const Scenario* scenario, const RunnerResult* result) {
    fprintf(out, "[TRACE] Cycle detected in wait-for graph:");
    for (int i = 0; i < result->cycle_length; i++) {
        int id = result->cycle[i];
        const char* name = (size_t)id < scenario->thread_count ? scenario->threads[id] : "?";
        fprintf(out, "%s %s", i == 0 ? "" : " ->", name);
    }
    fprintf(out, "\n");
}

//Cancels one thread of the cycle and waits until it has let go of everything
static int recover(Engine* e, const Scenario* scenario, FILE* trace, RunnerResult* result) {
    int victim = recovery_select_victim(e->recovery, result->cycle, result->cycle_length);
    Worker* worker = NULL;
    for (int i = 0; i < e->worker_count; i++) {
        if (e->workers[i]->thread_id == victim) worker = e->workers[i];
    }
    //a victim that was already cancelled means recovery did not break the cycle
    if (worker == NULL || rm_is_cancelled(e->rm, victim)) {
        return EDEADLK;
    }

    const long start = now_us();
    int err = recovery_cancel_victim(e->recovery, victim);
    if (err != 0) {
        return err;
    }

    for (int waited = 0; waited < RUNNER_STOP_GRACE_MS && !worker_settled(worker); waited++) {
        sleep_ms(1);
    }
    if (!worker_settled(worker)) {
        return ETIMEDOUT;
    }

    const long took = now_us() - start;
    result->recovery_us += took;
    result->victims[result->victim_count++] = victim;
    obs_log_message("RECOVERY", "victim thread id %d ended after %ld us", victim, took);
    if (trace != NULL) {
        fprintf(trace, "[TRACE] Recovery: cancelled %s, released its resources after %ld us\n",
                scenario->threads[victim], took);
    }
    return 0;
}

//Recovery from livelock by process termination (Lecture 6): cancels the stuck thread that holds
//the fewest resources and waits until it has given everything back. 0 on success
static int cancel_liveness_victim(Engine* e, const Scenario* scenario, FILE* trace, RunnerResult* result,
                                  const int* stuck_ids, int stuck_count) {
    int victim = recovery_select_victim(e->recovery, stuck_ids, stuck_count);
    Worker* worker = NULL;
    for (int i = 0; i < e->worker_count; i++) {
        if (e->workers[i]->thread_id == victim) worker = e->workers[i];
    }
    if (worker == NULL || rm_is_cancelled(e->rm, victim) || result->victim_count >= MAX_THREADS) {
        return EDEADLK;
    }

    const long start = now_us();
    int err = recovery_cancel_victim(e->recovery, victim);
    if (err != 0) {
        return err;
    }
    for (int waited = 0; waited < RUNNER_STOP_GRACE_MS && !worker_settled(worker); waited++) {
        sleep_ms(1);
    }
    if (!worker_settled(worker)) {
        return ETIMEDOUT;
    }

    const long took = now_us() - start;
    result->recovery_us += took;
    result->victims[result->victim_count++] = victim;
    obs_log_message("RECOVERY", "livelock: victim thread id %d ended after %ld us", victim, took);
    if (trace != NULL) {
        fprintf(trace, "[TRACE] Recovery from livelock: cancelled %s after %ld us\n",
                scenario->threads[victim], took);
    }
    return 0;
}

RunnerOptions runner_default_options(void) {
    RunnerOptions options;
    options.timeout_ms = 3000;
    options.poll_interval_ms = 10;
    options.livelock_retries = 1000;
    options.recover = false;
    options.aging = false;
    options.recover_liveness = false;
    options.starvation_bypasses = 0;
    options.trace = NULL;
    return options;
}
//print out
const char* runner_outcome_name(RunnerOutcome outcome) {
    switch (outcome) {
        case RUNNER_COMPLETED: return "completed";
        case RUNNER_DEADLOCK:  return "deadlock";
        case RUNNER_LIVELOCK:  return "livelock";
        case RUNNER_TIMEOUT:   return "timeout";
        case RUNNER_ERROR:     return "error";
        case RUNNER_STARVATION: return "starvation";
        case RUNNER_RECOVERED: return "recovered";
    }
    return "unknown";
}

int runner_run(const Scenario* scenario, const RunnerOptions* options, RunnerResult* result, bool detector_enabled) {
    if (scenario == NULL || result == NULL) {
        return EINVAL;
    }

    RunnerOptions defaults = runner_default_options();
    if (options == NULL) {
        options = &defaults;
    }
    if (options->timeout_ms <= 0 || options->poll_interval_ms <= 0 || options->livelock_retries <= 0) {
        return EINVAL;
    }

    memset(result, 0, sizeof(*result));
    result->detection_latency_ms = -1;

    for (size_t i = 0; i < scenario->instruction_count; i++) {
        if (scenario->instructions[i].type == INSTRUCTION_WORK) {
            result->work_units_total += scenario->instructions[i].duration;
        }
    }

    const AllocationPolicy* policy = find_policy(scenario->policy);
    if (policy == NULL) {
        return EINVAL;
    }

    int ops_per_thread[MAX_THREADS] = {0};
    int err = validate(scenario, ops_per_thread);
    if (err != 0) {
        return err;
    }

    Engine engine;
    err = engine_build(&engine, scenario, policy, detector_enabled);
    if (err != 0) {
        return err;
    }
    if (options->aging) {
        rm_set_aging(engine.rm, true);
    }

    FILE* trace = options->trace;
    if (trace != NULL) {
        fprintf(trace, "[TRACE] Entering scenario %s\n", scenario->name != NULL ? scenario->name : "(unnamed)");
        fprintf(trace, "[TRACE] %zu resources, %zu threads (%d running), %zu instructions\n",
                scenario->resource_count, scenario->thread_count, engine.worker_count,
                scenario->instruction_count);
    }

    const long start = now_ms();
    const long start_us = now_us();
    int started_err = 0;

    for (int i = 0; i < engine.worker_count && started_err == 0; i++) {
        started_err = worker_start(engine.workers[i]);
        if (trace != NULL && started_err == 0) {
            fprintf(trace, "[TRACE] %s started\n", scenario->threads[engine.workers[i]->thread_id]);
        }
    }

    if (started_err != 0) {
        engine_shutdown(&engine);
        return started_err;
    }

    int deadlock_streak = 0;
    int last_total_acquires = 0;          // the total tally at the last poll
    int idle_polls = 0;                   // polls in a row where nobody got anything
    int stuck_polls[MAX_THREADS] = {0};   // for each thread: polls in a row it was stuck
    RunnerOutcome outcome = RUNNER_TIMEOUT;

    for (;;) {
        sleep_ms(options->poll_interval_ms);

        if (any_failed(&engine)) {
            outcome = RUNNER_ERROR;
            break;
        }

        if (all_settled(&engine)) {
            outcome = result->victim_count > 0 ? RUNNER_RECOVERED : RUNNER_COMPLETED;
            break;
        }

        if (engine.detector != NULL) {
            int cycle[MAX_THREADS];
            int cycle_length = 0;
            if (detector_detect_deadlock(engine.detector, cycle, &cycle_length, MAX_THREADS) == EDEADLK) {
                deadlock_streak++;
                if (deadlock_streak >= RUNNER_DEADLOCK_CONFIRMATIONS) {
                    obs_log_message("DETECTOR", "Deadlock confirmed after %d consecutive polls", deadlock_streak);

                    if (cycle_length > MAX_THREADS) cycle_length = MAX_THREADS;
                    memcpy(result->cycle, cycle, (size_t)cycle_length * sizeof(int));
                    result->cycle_length = cycle_length;
                    if (result->detection_latency_ms < 0) { //with recovery, only the first deadlock is timed
                        result->detection_latency_ms = now_ms() - problem_start_ms(&engine, cycle, cycle_length);
                    }
                    if (options->recover) {
                        if (trace != NULL) {
                            trace_cycle(trace, scenario, result);
                        }
                        if (recover(&engine, scenario, trace, result) == 0) {
                            deadlock_streak = 0;
                            continue; //the others carry on, another cycle may still form
                        }
                    }
                    outcome = RUNNER_DEADLOCK;
                    break;
                }
            } else {
                deadlock_streak = 0;
            }

            // QUESTION 1: Did ANYONE get a resource since the last poll?
            // Add up every thread's tally...
            int total_acquires = 0;
            for (int i = 0; i < engine.worker_count; i++) {
                total_acquires += engine.workers[i]->acquires;
            }
            // ...if the total went up, someone got something.
            bool someone_progressed = total_acquires != last_total_acquires;
            last_total_acquires = total_acquires;
            // Count polls in a row where NOBODY got anything (back to 0 if someone did).
            idle_polls = someone_progressed ? 0 : idle_polls + 1;

            // QUESTION 2: Which threads are stuck, and for how long?
            bool livelocked = false;
            int starved_id = -1;   // -1 means "nobody starved (yet)"
            int stuck_ids[MAX_THREADS];
            int stuck_count = 0;
            for (int i = 0; i < engine.worker_count; i++) {
                Worker* w = engine.workers[i];
                // "stuck" = still running, failed 1000+ times, never finished
                bool stuck = !worker_settled(w) && detector_detect_livelock(w, options->livelock_retries);
                stuck_polls[i] = stuck ? stuck_polls[i] + 1 : 0;
                if (stuck) stuck_ids[stuck_count++] = w->thread_id;

                // LIVELOCK rule: this thread is stuck AND the whole system is frozen
                if (stuck && idle_polls >= RUNNER_LIVELOCK_IDLE_POLLS) {
                    livelocked = true;
                }
                // STARVATION rule: this thread is stuck for a while BUT others get resources
                // Optional stricter rule: it must also have been passed over on its request
                // (others got the very resource it keeps asking for)
                bool passed_over = options->starvation_bypasses <= 0 ||
                    rm_bypass_count(engine.rm, w->thread_id) >= options->starvation_bypasses;
                if (stuck_polls[i] >= RUNNER_STARVATION_POLLS && idle_polls == 0 && passed_over) {
                    starved_id = w->thread_id;
                }
            }

            // Give the answer and stop watching
            if (livelocked) {
                obs_log_message("DETECTOR", "Livelock confirmed after %d idle polls", idle_polls);
                result->detection_latency_ms = now_ms() - problem_start_ms(&engine, stuck_ids, stuck_count);

                // Opt-in recovery: one victim stops retrying and gives back what it holds
                if (options->recover_liveness &&
                    cancel_liveness_victim(&engine, scenario, trace, result, stuck_ids, stuck_count) == 0) {
                    idle_polls = 0;
                    memset(stuck_polls, 0, sizeof(stuck_polls));
                    continue;
                }

                outcome = RUNNER_LIVELOCK;
                break;
            }
            if (starved_id >= 0) {
                obs_log_message("DETECTOR", "Starvation detected for T%d", starved_id);

                result->starved_thread = starved_id;
                result->detection_latency_ms = now_ms() - problem_start_ms(&engine, &starved_id, 1);

                // Opt-in recovery by aging (Lecture 5): from now on the thread that has waited
                // longest is served first, so the starved thread is next
                if (options->recover_liveness && !rm_aging_enabled(engine.rm)) {
                    rm_set_aging(engine.rm, true);
                    result->aging_recovery = true;
                    obs_log_message("RECOVERY", "starvation: aging switched on for T%d", starved_id);
                    if (trace != NULL) {
                        fprintf(trace, "[TRACE] Recovery from starvation: aging switched on for %s\n",
                                scenario->threads[starved_id]);
                    }
                    memset(stuck_polls, 0, sizeof(stuck_polls));
                    continue;
                }

                outcome = RUNNER_STARVATION;
                break;
            }
        }
        
        if (now_ms() - start > options->timeout_ms) {
            outcome = RUNNER_TIMEOUT;
            break;
        }
    }

    //Everything finished, but only because aging was switched on against a starvation
    if (outcome == RUNNER_COMPLETED && result->aging_recovery) {
        outcome = RUNNER_RECOVERED;
    }

    result->outcome = outcome;
    result->elapsed_ms = now_ms() - start;

    //Exact workload time: when the last thread ended (only when every thread ended)
    result->work_us = -1;
    if (all_settled(&engine)) {
        long last_end = 0;
        bool all_have_time = true;
        for (int i = 0; i < engine.worker_count; i++) {
            if (engine.workers[i]->finished_at_us == 0) all_have_time = false;
            else if (engine.workers[i]->finished_at_us > last_end) last_end = engine.workers[i]->finished_at_us;
        }
        if (all_have_time && last_end > 0) result->work_us = last_end - start_us;
    }

    result->worker_count = engine.worker_count;
    for (int i = 0; i < engine.worker_count; i++) {
        result->work_units_done += engine.workers[i]->work_units_done;
        result->tasks_completed += engine.workers[i]->tasks_completed;
    }

    if (trace != NULL) {
        if (outcome == RUNNER_DEADLOCK && !options->recover) {
            trace_cycle(trace, scenario, result);
        }
        fprintf(trace, "[TRACE] Scenario ended: %s after %ld ms\n", runner_outcome_name(outcome), result->elapsed_ms);
    }

    result->abandoned = !engine_shutdown(&engine);
    if (result->abandoned && trace != NULL) {
        fprintf(trace, "[TRACE] Threads are still blocked, their engine was left allocated\n");
    }

    return 0;
}
