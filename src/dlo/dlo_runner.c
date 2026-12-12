#define _POSIX_C_SOURCE 200809L
#include "dlo/dlo_runner.h"

#include <errno.h>
#include <string.h>
#include <time.h>

#include "detector.h"
#include "resource_manager.h"
#include "wfg.h"
#include "worker.h"
#include "workload_generator.h"

//How long stopped workers get to leave before the engine is declared stuck
#define RUNNER_STOP_GRACE_MS 200
//A cycle must be seen on this many polls in a row before it counts as a deadlock
//The wait-for graph can briefly hold a stale edge, a real deadlock never goes away
#define RUNNER_DEADLOCK_CONFIRMATIONS 2

//Policy registry: maps the name written in the .dlo file to a policy
//blocking, hold_and_wait and no_preemption all wait indefinitely and can
//deadlock, try_lock never waits (EBUSY) and bounded_retry never waits in the
//policy itself: the worker retries EBUSY up to the policy retry_limit and
//then fails with ETIMEDOUT, breaking an indefinite wait
typedef struct PolicyEntry {
    const char* name;
    const AllocationPolicy* policy;
} PolicyEntry;

static const PolicyEntry policy_registry[] = {
    { "blocking",      &rm_blocking_policy },
    { "hold_and_wait", &rm_hold_and_wait_policy },
    { "no_preemption", &rm_no_preemption_policy },
    { "try_lock",      &rm_try_lock_policy },
    { "non_blocking",  &rm_try_lock_policy },
    { "bounded_retry", &rm_bounded_retry_policy },
    { "timeout",       &rm_bounded_retry_policy }
};

typedef struct Engine {
    WaitForGraph* wfg;
    ResourceManager* rm;
    WorkloadGenerator* wg;
    Detector* detector;
    Worker* workers[MAX_THREADS];
    int worker_count;
} Engine;

static long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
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
    if (e->detector != NULL) detector_destroy(e->detector);
    if (e->wg != NULL) wg_destroy(e->wg);
    //rm_destroy reports resources that are still locked, for example by a thread that finished
    //without releasing, it still frees everything else so the error is not interesting here
    if (e->rm != NULL) (void)rm_destroy(e->rm);
    if (e->wfg != NULL) wfg_destroy(e->wfg);
}

// builds the engine, no thread is started, so a failure can simply destroy what exists
static int engine_build(Engine* e, const Scenario* scenario, const AllocationPolicy* policy) {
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

    e->detector = detector_init(e->wfg);
    if (e->detector == NULL) { 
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
        if (w->finished && !w->has_made_progress) return true;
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

static void trace_cycle(FILE* out, const Scenario* scenario, const RunnerResult* result) {
    fprintf(out, "[TRACE] Cycle detected in wait-for graph:");
    for (int i = 0; i < result->cycle_length; i++) {
        int id = result->cycle[i];
        const char* name = (size_t)id < scenario->thread_count ? scenario->threads[id] : "?";
        fprintf(out, "%s %s", i == 0 ? "" : " ->", name);
    }
    fprintf(out, "\n");
}

RunnerOptions runner_default_options(void) {
    RunnerOptions options;
    options.timeout_ms = 3000;
    options.poll_interval_ms = 10;
    options.livelock_retries = 1000;
    options.trace = NULL;
    return options;
}

const char* runner_outcome_name(RunnerOutcome outcome) {
    switch (outcome) {
        case RUNNER_COMPLETED: return "completed";
        case RUNNER_DEADLOCK:  return "deadlock";
        case RUNNER_LIVELOCK:  return "livelock";
        case RUNNER_TIMEOUT:   return "timeout";
        case RUNNER_ERROR:     return "error";
    }
    return "unknown";
}

int runner_run(const Scenario* scenario, const RunnerOptions* options, RunnerResult* result) {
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
    err = engine_build(&engine, scenario, policy);
    if (err != 0) {
        return err;
    }

    FILE* trace = options->trace;
    if (trace != NULL) {
        fprintf(trace, "[TRACE] Entering scenario %s\n", scenario->name != NULL ? scenario->name : "(unnamed)");
        fprintf(trace, "[TRACE] %zu resources, %zu threads (%d running), %zu instructions\n",
                scenario->resource_count, scenario->thread_count, engine.worker_count,
                scenario->instruction_count);
    }

    const long start = now_ms();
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
    RunnerOutcome outcome = RUNNER_TIMEOUT;

    for (;;) {
        sleep_ms(options->poll_interval_ms);

        if (any_failed(&engine)) {
            outcome = RUNNER_ERROR;
            break;
        }

        if (all_settled(&engine)) {
            outcome = RUNNER_COMPLETED;
            break;
        }

        int cycle[MAX_THREADS];
        int cycle_length = 0;
        if (detector_detect_deadlock(engine.detector, cycle, &cycle_length, MAX_THREADS) == EDEADLK) {
            deadlock_streak++;
            if (deadlock_streak >= RUNNER_DEADLOCK_CONFIRMATIONS) {
                if (cycle_length > MAX_THREADS) cycle_length = MAX_THREADS;
                memcpy(result->cycle, cycle, (size_t)cycle_length * sizeof(int));
                result->cycle_length = cycle_length;
                outcome = RUNNER_DEADLOCK;
                break;
            }
        } else {
            deadlock_streak = 0;
        }

        bool livelocked = false;
        for (int i = 0; i < engine.worker_count; i++) {
            if (!worker_settled(engine.workers[i]) &&
                detector_detect_livelock(engine.workers[i], options->livelock_retries)) {
                livelocked = true;
            }
        }
        if (livelocked) {
            outcome = RUNNER_LIVELOCK;
            break;
        }

        if (now_ms() - start >= options->timeout_ms) {
            outcome = RUNNER_TIMEOUT;
            break;
        }
    }

    result->outcome = outcome;
    result->elapsed_ms = now_ms() - start;

    if (trace != NULL) {
        if (outcome == RUNNER_DEADLOCK) {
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
