//nanosleep is POSIX, and CMAKE_C_EXTENSIONS is OFF
#define _POSIX_C_SOURCE 200809L
#include "worker.h"
#include "resource_manager.h"
#include "obs_log.h"

#include <errno.h>
#include <stdlib.h>
#include <time.h>

static void* worker_routine(void* arg) {
    //the exit code is carried through worker state, the pthread result is not used
    Worker* worker = (Worker*)arg;
    worker_run(worker);
    //exact end time, so a benchmark is not rounded up to the runner's polling interval
    struct timespec end;
    clock_gettime(CLOCK_MONOTONIC, &end);
    worker->finished_at_us = (long)end.tv_sec * 1000000L + end.tv_nsec / 1000L;
    worker->finished = true;
    return NULL;
}

//Remember what this task has taken so an interrupted task can give it all back
static void worker_remember_held(int* held, int* held_count, int resource_id) {
    if (*held_count < MAX_TASK_OPS) {
        held[*held_count] = resource_id;
        (*held_count)++;
    }
}

static void worker_forget_held(int* held, int* held_count, int resource_id) {
    for (int i = *held_count - 1; i >= 0; i--) {
        if (held[i] == resource_id) {
            for (int j = i; j < *held_count - 1; j++) {
                held[j] = held[j + 1];
            }
            (*held_count)--;
            return;
        }
    }
}

static void worker_release_all(ResourceManager* rm, int thread_id, int* held, int* held_count) {
    //Reverse order mirrors normal unwinding and releases the innermost resource first
    while (*held_count > 0) {
        (*held_count)--;
        (void)rm_release(rm, thread_id, held[*held_count]);
    }
}

//The retry loop lives here, not in the policy: the policy supplies the budget,
//and only retryable denials (EBUSY / EAGAIN) are retried. A blocking or
//nonblocking policy has budget 0, the bounded retry and avoidance policies use
//RM_BOUNDED_RETRY_LIMIT.
#define WORKER_RETRY_LOG_INTERVAL 100
#define WORKER_RETRY_SLEEP_INTERVAL (100)
#define WORKER_RETRY_SLEEP_NS (1 * 1000 * 1000L) //1 ms

//Not granted right now, but the state may change and the request can be retried.
static bool worker_retryable_denial(int res) {
    return res == EBUSY || res == EAGAIN;
}

static long worker_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static int worker_acquire(Worker* worker, int resource_id) {
    ResourceManager* rm = worker->generator->rm;
    int retry_limit = rm_retry_limit(rm);

    int res = rm_acquire(rm, worker->thread_id, resource_id);
    if (res == 0) {
        return 0;
    }

    worker->retry++;
    worker->yield++;
    
    bool will_retry = worker_retryable_denial(res) && retry_limit > 0;
    obs_log_worker_retry(worker->thread_id, resource_id, res, worker->retry, worker->yield, will_retry);

    if (!will_retry) {
        return res;
    }

    for (int attempt = 0; attempt < retry_limit; attempt++) {
        if (!worker->running) {
            return EINTR;
        }

        //Give the detector a chance to poll on platforms with coarse sleeps
        if ((attempt + 1) % WORKER_RETRY_SLEEP_INTERVAL == 0) {
            struct timespec ts = { 0, WORKER_RETRY_SLEEP_NS };
            (void)nanosleep(&ts, NULL);
        }

        res = rm_acquire(rm, worker->thread_id, resource_id);
        if (res == 0) {
            return 0;
        }

        worker->retry++;
        worker->yield++;

        bool retryable = worker_retryable_denial(res);
        bool will_retry = retryable && attempt + 1 < retry_limit;

        //Log after some interval to reduce logging frequency (too much will flood the terminal)
        if (worker->yield % WORKER_RETRY_LOG_INTERVAL == 0 || !will_retry) {
            obs_log_worker_retry(worker->thread_id, resource_id, res, worker->retry, worker->yield, will_retry);
        }

        if (!retryable) {
            return res;
        }
    }

    obs_log_retry_giveup(worker->thread_id, resource_id, retry_limit);
    return ETIMEDOUT;
}

static int worker_execute_task(Worker* worker, const WorkloadTask* task) {
    ResourceManager* rm = worker->generator->rm;
    if (rm == NULL) {
        return EINVAL;
    }

    int held[MAX_TASK_OPS];
    int held_count = 0;

    for (int i = 0; i < task->op_count; i++) {
        if (!worker->running) {
            worker_release_all(rm, worker->thread_id, held, &held_count);
            return EINTR;
        }

        const TaskOp* op = &task->ops[i];
        int res;

        switch (op->type) {
            case OP_ACQUIRE:
                worker->wait_since_ms = worker_now_ms(); //start the stopwatch
                res = worker_acquire(worker, op->resource_id);
                worker->wait_since_ms = 0;               //not waiting anymore
                if (res != 0) {
                    //Any failed acquire ends the task: the ops after it (work, release)
                    //assume a resource this worker does not own, so running them would only fail with EPERM on release.
                    //Give back what is held and stop.
                    worker_release_all(rm, worker->thread_id, held, &held_count);
                    return res;
                }
                worker_remember_held(held, &held_count, op->resource_id);
                worker->acquires++;
                worker->ops_done++;
                worker->yield = 0;
                break;

            case OP_WORK:
                for (int unit = 0; unit < op->work_units; unit++) {
                    if (!worker->running) {
                        worker_release_all(rm, worker->thread_id, held, &held_count);
                        return EINTR;
                    }
                    struct timespec ts = { 0, 1 * 1000 * 1000L }; // 1ms
                    if (nanosleep(&ts, NULL) != 0 && errno != EINTR) {
                        worker_release_all(rm, worker->thread_id, held, &held_count);
                        return EINVAL;
                    }
                    worker->work_units_done++;
                }
                worker->ops_done++;
                break;

            case OP_RELEASE:
                res = rm_release(rm, worker->thread_id, op->resource_id);
                if (res != 0) {
                    worker_release_all(rm, worker->thread_id, held, &held_count);
                    return res;
                }
                worker_forget_held(held, &held_count, op->resource_id);
                worker->ops_done++;
                break;

            default:
                worker_release_all(rm, worker->thread_id, held, &held_count);
                return EINVAL;
        }
    }

    worker->has_made_progress = true;
    worker->tasks_completed++;
    return 0;
}

Worker* worker_init(int thread_id, WorkloadGenerator* generator) {
    if (generator == NULL) {
        return NULL;
    }

    if (thread_id < 0 || thread_id >= MAX_THREADS) {
        return NULL;
    }

    Worker* worker = malloc(sizeof(Worker));
    if (worker == NULL) {
        return NULL;
    }

    worker->thread_id = thread_id;
    worker->generator = generator;
    worker->retry = 0;
    worker->yield = 0;
    worker->acquires = 0;
    worker->work_units_done = 0;
    worker->ops_done = 0;
    worker->tasks_completed = 0;
    worker->wait_since_ms = 0;
    worker->finished_at_us = 0;
    worker->has_made_progress = false;
    worker->thread = 0;
    worker->started = false;
    worker->running = false;
    worker->finished = false;

    return worker;
}

int worker_start(Worker* worker) {
    if (worker == NULL || worker->generator == NULL) {
        return EINVAL;
    }

    // exit if already started
    if (worker->started) {
        return 0;
    }

    worker->has_made_progress = false;
    worker->work_units_done = 0;
    worker->ops_done = 0;
    worker->tasks_completed = 0;
    worker->finished = false;
    worker->running = true;

    const int err = pthread_create(&worker->thread, NULL, worker_routine, worker);
    if (err != 0) {
        // roll back the launch flags so start can be retried
        worker->running = false;
        return err;
    }

    worker->started = true;
    return 0;
}

int worker_run(Worker* worker) {
    if (worker == NULL || worker->generator == NULL) {
        return EINVAL;
    }

    // fetch one workload at a time, targeted to this worker
    while (worker->running) {
        WorkloadTask* task = wg_fetch_next(worker->generator, worker->thread_id);
        if (task == NULL) {
            break;
        }

        int result = worker_execute_task(worker, task);
        if (result != 0) {
            worker->running = false;
            return result;
        }
    }

    return 0;
}

int worker_stop(Worker* worker) {
    if (worker == NULL || worker->generator == NULL) {
        return EINVAL;
    }

    //only flips the flag, waiting happens in worker_destroy
    worker->running = false;
    return 0;
}

int worker_destroy(Worker* worker) {
    if (worker == NULL || worker->generator == NULL) {
        return EINVAL;
    }

    //A destroy without an explicit stop must not leave the thread running
    worker->running = false;

    if (worker->started) {
        int err = pthread_join(worker->thread, NULL);
        if (err != 0) {
            return err;
        }
        worker->started = false;
    }

    //worker_init allocated the struct, so it is released here
    free(worker);
    return 0;
}
