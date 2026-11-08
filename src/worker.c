#include <errno.h>
#include <worker.h>
#include <resource_manager.h>

static void* worker_routine(void* arg) {
    //the exit code is carried through worker state, the pthread result is not used
    worker_run((Worker*)arg);
    return NULL;
}

static int worker_execute_task(Worker* worker, const WorkloadTask* task) {
    ResourceManager* rm = worker->generator->rm;
    if (rm == NULL) {
        return EINVAL;
    }

    for (int i = 0; i < task->op_count; i++) {
        if (!worker->running) {
            return EINTR;
        }

        const TaskOp* op = &task->ops[i];
        int res;

        switch (op->type) {
            case OP_ACQUIRE:
                res = rm_acquire(rm, worker->thread_id, op->resource_id);
                if (res != 0) {
                    worker->retry++;
                    worker->yield++;
                    continue;
                }
                worker->yield = 0;
                break;

            case OP_WORK:
                for (int unit = 0; unit < op->work_units; unit++) {
                    if (!worker->running) {
                        return EINTR;
                    }
                    struct timespec ts = { 0, 1 * 1000 * 1000L }; // 1ms
                    if (nanosleep(&ts, NULL) != 0 && errno != EINTR) {
                        return EINVAL;
                    }
                }
                break;

            case OP_RELEASE:
                res = rm_release(rm, worker->thread_id, op->resource_id);
                if (res != 0) {
                    return res;
                }
                break;

            default:
                return EINVAL;
        }
    }

    worker->has_made_progress = true;
    return 0;
}

int worker_init(Worker* worker, int thread_id, WorkloadGenerator* generator) {
    if (worker == NULL || generator == NULL) {
        return EINVAL;
    }

    if (thread_id < 0 || thread_id >= MAX_THREADS) {
        return EINVAL;
    }

    worker->thread_id = thread_id;
    worker->generator = generator;
    worker->retry = 0;
    worker->yield = 0;
    worker->has_made_progress = false;
    worker->thread = 0;
    worker->started = false;
    worker->running = false;

    return 0;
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

    if (worker->started) {
        int err = pthread_join(worker->thread, NULL);
        if (err != 0) {
            return err;
        }
        worker->started = false;
    }

    return 0;
}
