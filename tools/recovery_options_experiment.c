//Recovery options experiment
//Runs scenario files as they are written, each with the policy it declares, and compares how much
//work survives and how long it takes. The cases take turns run by run (A, B, C, A, B, C, ...), so a
//slow moment of the machine affects all of them alike.
//
//A scenario with the blocking policy is run three times:
//  no_recovery          detector reports a deadlock, nothing is done (control)
//  cancel_victim        detector finds the cycle, RecoveryEngine cancels one thread
//  cancel_victim_runner the same, but through runner_run (cross-check of the harness)
//A scenario with any other policy is run twice:
//  policy_only          only the policy, no detector
//  policy_runner        through runner_run, which also says how the detector classifies the run
//
//The harness rows come from an own poll loop over the engine parts, because runner_run ends a run as
//"error" when any worker aborts, and stops the others, so it cannot say how much work survives.
//
//Output: one CSV line per run and case on stdout, a summary on stderr. -1 means "no value".
//Usage: recovery_options_experiment <runs> <deadline_ms> <scenario.dlo>...
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "detector.h"
#include "dlo/dlo_parser.h"
#include "dlo/dlo_runner.h"
#include "dlo/dlo_scenario.h"
#include "obs_log.h"
#include "recovery.h"
#include "resource_manager.h"
#include "wfg.h"
#include "worker.h"
#include "workload_generator.h"

#define MAX_RUNS 1000
#define MAX_FILES 32
#define MAX_CASES (MAX_FILES * 3)
#define OUTCOME_COUNT 7          //RunnerOutcome values
#define POLL_MS 10               //same as the runner's default
#define CONFIRMATIONS 2          //same as RUNNER_DEADLOCK_CONFIRMATIONS
#define VICTIM_GRACE_MS 200      //same as RUNNER_STOP_GRACE_MS
#define CLEANUP_GRACE_MS 500

typedef enum Executor { EXEC_HARNESS, EXEC_RUNNER } Executor;

typedef struct Variant {
    const char* name;
    bool detector;
    bool cancel_victim;
    Executor executor;
} Variant;

static const Variant blocking_variants[] = {
    { "no_recovery",          true,  false, EXEC_HARNESS },
    { "cancel_victim",        true,  true,  EXEC_HARNESS },
    { "cancel_victim_runner", true,  true,  EXEC_RUNNER  },
};

static const Variant policy_variants[] = {
    { "policy_only",   false, false, EXEC_HARNESS },
    { "policy_runner", true,  true,  EXEC_RUNNER  },
};

typedef struct File {
    char label[64];  //file name without directory and .dlo
    char* text;
    const char* policy_name;
    const AllocationPolicy* policy;
    int threads;     //threads that have at least one instruction
} File;

typedef struct Metrics {
    bool ended;          //every thread ended before the deadline
    int outcome;         //RunnerOutcome, -1 for the harness
    int completed;       //threads that ran their whole task, -1 if unknown
    int aborted;         //threads that ended early (cancelled, refused, gave up), -1 if unknown
    int unresolved;      //threads still stuck at the deadline, -1 if unknown
    char aborted_names[256];
    long resolve_us;     //start until the last thread ended, -1 if not all ended
    long detect_ms;      //problem formed until the detector reported it, -1 if nothing reported
    long recovery_us;    //cancel request until the victim let go, 0 if no cancel
    long retries;        //failed attempts summed over the threads, -1 if unknown
    long cpu_us;         //CPU time of the whole process during the run, -1 if unknown
    bool abandoned;
} Metrics;

static long now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000000L + ts.tv_nsec / 1000L;
}

static long now_ms(void) {
    return now_us() / 1000L;
}

static long cpu_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return (long)ts.tv_sec * 1000000L + ts.tv_nsec / 1000L;
}

static void sleep_ms(int ms) {
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}

static char* read_file(const char* path) {
    FILE* f = fopen(path, "rb");
    if (f == NULL) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    char* text = calloc((size_t)size + 1, 1);
    if (text != NULL && fread(text, 1, (size_t)size, f) != (size_t)size) {
        free(text);
        text = NULL;
    }
    fclose(f);
    return text;
}

//the policy registry of the runner is private, so it is listed again
static const AllocationPolicy* find_policy(const char* name) {
    static const struct { const char* name; const AllocationPolicy* policy; } registry[] = {
        { "blocking",      &rm_blocking_policy },
        { "hold_and_wait", &rm_blocking_policy },
        { "no_preemption", &rm_blocking_policy },
        { "prevention",    &rm_prevention_policy },
        { "avoidance",     &rm_avoidance_policy },
        { "ordered",       &rm_ordered_policy },
        { "nonblocking",   &rm_nonblocking_policy },
        { "bounded_retry", &rm_bounded_retry_policy },
    };
    for (size_t i = 0; i < sizeof(registry) / sizeof(registry[0]); i++) {
        if (name == NULL || strcmp(registry[i].name, name) == 0) return registry[i].policy;
    }
    return NULL;
}

static const char* policy_label(const AllocationPolicy* policy) {
    if (policy == &rm_blocking_policy) return "blocking";
    if (policy == &rm_prevention_policy) return "prevention";
    if (policy == &rm_avoidance_policy) return "avoidance";
    if (policy == &rm_ordered_policy) return "ordered";
    if (policy == &rm_nonblocking_policy) return "nonblocking";
    return "bounded_retry";
}

static Scenario* parse(const char* text) {
    Parser parser;
    parser_init(&parser, text);
    Scenario* scenario = NULL;
    parser_next_scenario(&parser, &scenario);
    return scenario;
}

static int load_file(File* file, const char* path) {
    const char* base = strrchr(path, '/');
    base = base != NULL ? base + 1 : path;
    snprintf(file->label, sizeof(file->label), "%.*s", (int)strcspn(base, "."), base);

    file->text = read_file(path);
    if (file->text == NULL) return ENOENT;
    Scenario* s = parse(file->text);
    if (s == NULL) return EINVAL;

    file->policy = find_policy(s->policy);
    file->threads = 0;
    int err = 0;
    for (size_t t = 0; t < s->thread_count; t++) {
        int ops = 0;
        for (size_t i = 0; i < s->instruction_count; i++) {
            if ((size_t)s->instructions[i].thread_id == t) ops++;
        }
        if (ops > 0) file->threads++;
        if (ops > MAX_TASK_OPS) err = E2BIG;
    }
    if (file->policy == NULL || s->thread_count > MAX_THREADS) err = EINVAL;
    if (file->policy != NULL) file->policy_name = policy_label(file->policy);
    scenario_destroy(s);
    return err;
}

//same translation as the runner: wait is work
static TaskOp translate(const Instruction* ins) {
    TaskOp op;
    op.resource_id = ins->resource_id;
    op.work_units = 0;
    switch (ins->type) {
        case INSTRUCTION_ACQUIRE: op.type = OP_ACQUIRE; break;
        case INSTRUCTION_RELEASE: op.type = OP_RELEASE; break;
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
            if ((size_t)ins->thread_id == t && task->op_count < MAX_TASK_OPS) {
                task->ops[task->op_count++] = translate(ins);
            }
        }
        if (task->op_count > 0) wg->task_count++;
    }
}

typedef struct Engine {
    WaitForGraph* wfg;
    ResourceManager* rm;
    WorkloadGenerator* wg;
    Detector* detector;
    RecoveryEngine* recovery;
    Worker* workers[MAX_THREADS];
    int worker_count;
} Engine;

static void engine_destroy(Engine* e) {
    for (int i = 0; i < e->worker_count; i++) worker_destroy(e->workers[i]);
    if (e->recovery != NULL) recovery_destroy(e->recovery);
    if (e->detector != NULL) detector_destroy(e->detector);
    if (e->wg != NULL) wg_destroy(e->wg);
    if (e->rm != NULL) (void)rm_destroy(e->rm);
    if (e->wfg != NULL) wfg_destroy(e->wfg);
}

static int engine_build(Engine* e, const Scenario* scenario, const AllocationPolicy* policy, bool detector) {
    memset(e, 0, sizeof(*e));
    e->wfg = wfg_init();
    if (e->wfg == NULL) goto nomem;
    e->rm = rm_create(scenario->resource_count, policy, e->wfg);
    if (e->rm == NULL) goto nomem;
    for (size_t r = 0; r < scenario->resource_count; r++) {
        if (rm_add_resource(e->rm, (int)r) != 0) goto nomem;
    }
    e->wg = wg_init(e->rm);
    if (e->wg == NULL) goto nomem;
    fill_workload(e->wg, scenario);
    if (detector) {
        e->detector = detector_init(e->wfg);
        if (e->detector == NULL) goto nomem;
    }
    e->recovery = recovery_init(e->rm);
    if (e->recovery == NULL) goto nomem;
    for (int i = 0; i < e->wg->task_count; i++) {
        e->workers[e->worker_count] = worker_init(e->wg->tasks[i].thread_id, e->wg);
        if (e->workers[e->worker_count] == NULL) goto nomem;
        e->worker_count++;
    }
    return 0;
nomem:
    engine_destroy(e);
    return ENOMEM;
}

static bool settled(const Worker* w) {
    return w->finished || !w->started;
}

static bool all_settled(const Engine* e) {
    for (int i = 0; i < e->worker_count; i++) {
        if (!settled(e->workers[i])) return false;
    }
    return true;
}

//the moment the trap closed: the last thread of the cycle to start waiting
static long problem_start_ms(const Engine* e, const int* ids, int count) {
    long latest = 0;
    for (int k = 0; k < count; k++) {
        for (int i = 0; i < e->worker_count; i++) {
            const Worker* w = e->workers[i];
            if (w->thread_id == ids[k] && w->wait_since_ms > latest) latest = w->wait_since_ms;
        }
    }
    return latest;
}

static void add_name(Metrics* m, const Scenario* scenario, int thread_id) {
    size_t used = strlen(m->aborted_names);
    snprintf(m->aborted_names + used, sizeof(m->aborted_names) - used, "%s%s",
             used > 0 ? "+" : "", scenario->threads[thread_id]);
}

//the same steps as the runner: pick the victim, cancel it, wait until it has let go
static int cancel_one(Engine* e, const int* cycle, int length, Metrics* m) {
    int victim = recovery_select_victim(e->recovery, cycle, length);
    Worker* worker = NULL;
    for (int i = 0; i < e->worker_count; i++) {
        if (e->workers[i]->thread_id == victim) worker = e->workers[i];
    }
    if (worker == NULL || rm_is_cancelled(e->rm, victim)) return EDEADLK;

    const long start = now_us();
    int err = recovery_cancel_victim(e->recovery, victim);
    if (err != 0) return err;
    for (int waited = 0; waited < VICTIM_GRACE_MS && !settled(worker); waited++) sleep_ms(1);
    if (!settled(worker)) return ETIMEDOUT;
    m->recovery_us += now_us() - start;
    return 0;
}

static int run_harness(const Scenario* scenario, const AllocationPolicy* policy, const Variant* variant,
                       int deadline_ms, Metrics* m) {
    Engine e;
    int err = engine_build(&e, scenario, policy, variant->detector);
    if (err != 0) return err;

    const long cpu_start = cpu_us();
    const long start_us = now_us();
    const long start_ms = now_ms();
    for (int i = 0; i < e.worker_count; i++) {
        err = worker_start(e.workers[i]);
        if (err != 0) return err; //the process exits, so the started threads need no cleanup
    }

    int streak = 0;
    for (;;) {
        sleep_ms(POLL_MS);
        if (all_settled(&e)) break;

        if (e.detector != NULL) {
            int cycle[MAX_THREADS];
            int length = 0;
            if (detector_detect_deadlock(e.detector, cycle, &length, MAX_THREADS) == EDEADLK) {
                streak++;
                if (streak >= CONFIRMATIONS) {
                    if (length > MAX_THREADS) length = MAX_THREADS;
                    if (m->detect_ms < 0) m->detect_ms = now_ms() - problem_start_ms(&e, cycle, length);
                    if (variant->cancel_victim) {
                        if (cancel_one(&e, cycle, length, m) != 0) break;
                        streak = 0;
                    }
                }
            } else {
                streak = 0;
            }
        }
        if (now_ms() - start_ms > deadline_ms) break;
    }

    //Sample what happened before the cleanup changes anything
    m->cpu_us = cpu_us() - cpu_start;
    m->retries = 0;
    long last_end = 0;
    for (int i = 0; i < e.worker_count; i++) {
        const Worker* w = e.workers[i];
        m->retries += w->retry;
        if (!settled(w)) {
            m->unresolved++;
        } else if (w->has_made_progress) {
            m->completed++;
        } else {
            m->aborted++;
            add_name(m, scenario, w->thread_id);
        }
        if (w->finished_at_us > last_end) last_end = w->finished_at_us;
    }
    m->ended = m->unresolved == 0;
    m->resolve_us = m->ended ? last_end - start_us : -1;

    //Cleanup: stop everything, and cancel so that blocked waiters leave too
    for (int i = 0; i < e.worker_count; i++) worker_stop(e.workers[i]);
    for (int i = 0; i < e.worker_count; i++) rm_cancel(e.rm, e.workers[i]->thread_id);
    for (int waited = 0; waited < CLEANUP_GRACE_MS && !all_settled(&e); waited += 5) sleep_ms(5);
    if (all_settled(&e)) {
        engine_destroy(&e);
    } else {
        m->abandoned = true; //a stuck thread would use freed memory, so the engine stays allocated
    }
    return 0;
}

//The real runner with recover on
static int run_runner(const Scenario* scenario, int threads, int deadline_ms, Metrics* m) {
    RunnerOptions ro = runner_default_options();
    ro.recover = true;
    ro.timeout_ms = deadline_ms;
    RunnerResult r;
    int err = runner_run(scenario, &ro, &r, true);
    if (err != 0) return err;

    m->outcome = (int)r.outcome;
    m->ended = r.outcome == RUNNER_RECOVERED || r.outcome == RUNNER_COMPLETED;
    //when the runner gives up early it does not say which threads would still have finished
    m->completed = m->ended ? threads - r.victim_count : -1;
    m->aborted = m->ended ? r.victim_count : -1;
    m->unresolved = m->ended ? 0 : -1;
    for (int i = 0; i < r.victim_count; i++) add_name(m, scenario, r.victims[i]);
    m->resolve_us = r.work_us;
    m->detect_ms = r.detection_latency_ms;
    m->recovery_us = r.recovery_us;
    m->abandoned = r.abandoned;
    return 0;
}

static int compare_long(const void* a, const void* b) {
    long x = *(const long*)a, y = *(const long*)b;
    return (x > y) - (x < y);
}

typedef struct Values {
    long v[MAX_RUNS];
    int n;
} Values;

static void push(Values* values, long value) {
    values->v[values->n++] = value;
}

//-1 when there are no values
static double median(Values* values) {
    int n = values->n;
    if (n == 0) return -1;
    qsort(values->v, (size_t)n, sizeof(long), compare_long);
    if (n % 2 == 1) return (double)values->v[n / 2];
    return (values->v[n / 2 - 1] + values->v[n / 2]) / 2.0;
}

typedef struct Case {
    const File* file;
    const Variant* variant;
    Values resolve_us, detect_ms, recovery_us, retries, completed, aborted;
    int runs, abandoned;
    int outcomes[OUTCOME_COUNT];
    int ended;
} Case;

static File files[MAX_FILES];
static Case cases[MAX_CASES];

static double average(const Values* values) {
    double sum = 0;
    for (int i = 0; i < values->n; i++) sum += (double)values->v[i];
    return values->n > 0 ? sum / values->n : -1;
}

static void print_number(double value, double scale, int width) {
    if (value < 0) fprintf(stderr, " %*s", width, "-");
    else fprintf(stderr, " %*.1f", width, value / scale);
}

int main(int argc, char** argv) {
    if (argc < 4 || argc - 3 > MAX_FILES) {
        fprintf(stderr, "Usage: %s <runs> <deadline_ms> <scenario.dlo>... (at most %d files)\n",
                argv[0], MAX_FILES);
        return 1;
    }
    int runs = atoi(argv[1]);
    int deadline_ms = atoi(argv[2]);
    if (runs < 1 || runs > MAX_RUNS || deadline_ms < 1) {
        fprintf(stderr, "runs must be 1..%d and deadline_ms > 0\n", MAX_RUNS);
        return 1;
    }

    int case_count = 0;
    for (int f = 0; f < argc - 3; f++) {
        int err = load_file(&files[f], argv[f + 3]);
        if (err != 0) {
            fprintf(stderr, "Cannot use %s: error %d\n", argv[f + 3], err);
            return 1;
        }
        bool blocking = files[f].policy == &rm_blocking_policy;
        const Variant* variants = blocking ? blocking_variants : policy_variants;
        int count = blocking ? 3 : 2;
        for (int v = 0; v < count; v++) {
            cases[case_count].file = &files[f];
            cases[case_count].variant = &variants[v];
            case_count++;
        }
    }
    obs_log_init(NULL, false);
    obs_log_enable(false);

    printf("run,scenario,policy,option,outcome,threads,completed,aborted,aborted_threads,unresolved,"
           "resolve_us,detect_ms,recovery_us,retries,cpu_us\n");
    for (int run = 1; run <= runs; run++) {
        for (int c = 0; c < case_count; c++) {
            Case* k = &cases[c];
            Scenario* scenario = parse(k->file->text);
            if (scenario == NULL) return 1;

            Metrics m;
            memset(&m, 0, sizeof(m));
            m.outcome = -1;
            m.resolve_us = -1;
            m.detect_ms = -1;
            m.retries = -1;
            m.cpu_us = -1;
            int err = k->variant->executor == EXEC_RUNNER
                          ? run_runner(scenario, k->file->threads, deadline_ms, &m)
                          : run_harness(scenario, k->file->policy, k->variant, deadline_ms, &m);
            if (err != 0) {
                fprintf(stderr, "Run %d (%s, %s) could not run: error %d\n", run, k->file->label,
                        k->variant->name, err);
                return 1;
            }

            const char* outcome = m.outcome >= 0 ? runner_outcome_name((RunnerOutcome)m.outcome)
                                                 : (m.ended ? "all_ended" : "stuck");
            printf("%d,%s,%s,%s,%s,%d,%d,%d,%s,%d,%ld,%ld,%ld,%ld,%ld\n", run, k->file->label,
                   k->file->policy_name, k->variant->name, outcome, k->file->threads, m.completed,
                   m.aborted, m.aborted_names[0] != '\0' ? m.aborted_names : "-", m.unresolved,
                   m.resolve_us, m.detect_ms, m.recovery_us, m.retries, m.cpu_us);

            k->runs++;
            k->ended += m.ended;
            k->abandoned += m.abandoned;
            if (m.outcome >= 0) k->outcomes[m.outcome]++;
            if (m.completed >= 0) push(&k->completed, m.completed);
            if (m.aborted >= 0) push(&k->aborted, m.aborted);
            if (m.resolve_us >= 0) push(&k->resolve_us, m.resolve_us);
            if (m.detect_ms >= 0) push(&k->detect_ms, m.detect_ms);
            if (m.recovery_us > 0) push(&k->recovery_us, m.recovery_us);
            if (m.retries >= 0) push(&k->retries, m.retries);
            if (!m.abandoned) scenario_destroy(scenario);
        }
    }

    fprintf(stderr, "# runs=%d deadline=%dms poll=%dms, medians except done and abort (averages)\n",
            runs, deadline_ms, POLL_MS);
    fprintf(stderr, "# %-34s %-20s %5s %10s %6s %10s %9s %11s %8s  %s\n", "scenario", "option", "ended",
            "done", "abort", "resolve_ms", "detect_ms", "recovery_us", "retries", "runner outcomes");
    for (int c = 0; c < case_count; c++) {
        Case* k = &cases[c];
        char done[32] = "-";
        if (k->completed.n > 0) {
            snprintf(done, sizeof(done), "%.2f/%d", average(&k->completed), k->file->threads);
        }
        fprintf(stderr, "# %-34s %-20s %4d%% %10s", k->file->label, k->variant->name,
                k->ended * 100 / k->runs, done);
        print_number(average(&k->aborted), 1, 6);
        print_number(median(&k->resolve_us), 1000, 10);
        print_number(median(&k->detect_ms), 1, 9);
        print_number(median(&k->recovery_us), 1, 11);
        print_number(median(&k->retries), 1, 8);
        fprintf(stderr, " ");
        for (int o = 0; o < OUTCOME_COUNT; o++) {
            if (k->outcomes[o] > 0) {
                fprintf(stderr, " %s:%d", runner_outcome_name((RunnerOutcome)o), k->outcomes[o]);
            }
        }
        if (k->abandoned > 0) fprintf(stderr, " (abandoned:%d)", k->abandoned);
        fprintf(stderr, "\n");
    }

    for (int f = 0; f < argc - 3; f++) free(files[f].text);
    return 0;
}
