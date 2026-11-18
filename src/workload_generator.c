#include "workload_generator.h"
#include "constants.h"

#include <stdlib.h>
#include <errno.h>

//helper to build one operation
static TaskOp wg_make_op(TaskOpType type, int resource_id, int work_units) {
    TaskOp op;
    op.type = type;
    op.resource_id = resource_id;
    op.work_units = work_units;
    return op;
}

static void wg_reset_locked(WorkloadGenerator* wg) {
    wg->task_count = 0;
}

static int wg_push_locked(WorkloadGenerator* wg, int thread_id, const TaskOp* ops, int op_count) {
    if (wg->task_count >= MAX_SCENARIO_TASKS || op_count > MAX_TASK_OPS) {
        return ENOMEM;
    }

    WorkloadTask* task = &wg->tasks[wg->task_count];
    task->thread_id = thread_id;
    task->consumed = false;

    for (int i = 0; i < op_count; i++) {
        task->ops[i] = ops[i];
    }
    task->op_count = op_count;

    wg->task_count++;
    return 0;
}

static int wg_scenario_cycles(const WorkloadGenerator* wg) {
    return wg->adversarialMode ? WG_CYCLES * 2 : WG_CYCLES;
}

static int wg_build_deadlock(WorkloadGenerator* wg) {
    int cycles = wg_scenario_cycles(wg);

    for (int c = 0; c < cycles; c++) {
        for (int t = 0; t < WG_ACTIVE_THREADS; t++) {
            int next = (t + 1) % WG_ACTIVE_THREADS;

            TaskOp ops[6];
            ops[0] = wg_make_op(OP_ACQUIRE, t, 0);
            ops[1] = wg_make_op(OP_WORK, t, WG_WORK_HEAVY);
            ops[2] = wg_make_op(OP_ACQUIRE, next, 0);
            ops[3] = wg_make_op(OP_WORK, next, WG_WORK_HEAVY);
            ops[4] = wg_make_op(OP_RELEASE, next, 0);
            ops[5] = wg_make_op(OP_RELEASE, t, 0);

            const int err = wg_push_locked(wg, t, ops, 6);
            if (err != 0) {
                return err;
            }
        }
    }

    return 0;
}

static int wg_build_livelock(WorkloadGenerator* wg) {
    int cycles = wg_scenario_cycles(wg);

    for (int c = 0; c < cycles; c++) {
        for (int t = 0; t < WG_ACTIVE_THREADS; t++) {
            TaskOp ops[3];
            ops[0] = wg_make_op(OP_ACQUIRE, WG_SHARED_RESOURCE, 0);
            ops[1] = wg_make_op(OP_WORK, WG_SHARED_RESOURCE, WG_WORK_LIGHT);
            ops[2] = wg_make_op(OP_RELEASE, WG_SHARED_RESOURCE, 0);

            const int err = wg_push_locked(wg, t, ops, 3);
            if (err != 0) {
                return err;
            }
        }
    }

    return 0;
}

static int wg_build_starvation(WorkloadGenerator* wg) {
    int cycles = wg_scenario_cycles(wg);

    for (int c = 0; c < cycles; c++) {
        for (int t = 0; t < WG_ACTIVE_THREADS; t++) {
            TaskOp ops[3];
            ops[0] = wg_make_op(OP_ACQUIRE, WG_SHARED_RESOURCE, 0);
            ops[1] = wg_make_op(OP_WORK, WG_SHARED_RESOURCE,
                                t == 0 ? WG_WORK_HEAVY : WG_WORK_LIGHT);
            ops[2] = wg_make_op(OP_RELEASE, WG_SHARED_RESOURCE, 0);

            const int err = wg_push_locked(wg, t, ops, 3);
            if (err != 0) {
                return err;
            }
        }
    }

    return 0;
}

static int wg_build_low_traffic(WorkloadGenerator* wg) {
    for (int t = 0; t < WG_ACTIVE_THREADS; t++) {
        int resource = WG_LOW_RESOURCE_BASE + t;

        TaskOp ops[3];
        ops[0] = wg_make_op(OP_ACQUIRE, resource, 0);
        ops[1] = wg_make_op(OP_WORK, resource, WG_WORK_HEAVY);
        ops[2] = wg_make_op(OP_RELEASE, resource, 0);

        const int err = wg_push_locked(wg, UNINITIALIZED_OWNER_ID, ops, 3);
        if (err != 0) {
            return err;
        }
    }

    return 0;
}

//every task hits the same shared resource: maximum contention
static int wg_build_high_traffic(WorkloadGenerator* wg) {
    int cycles = wg_scenario_cycles(wg);

    for (int c = 0; c < cycles; c++) {
        for (int t = 0; t < WG_ACTIVE_THREADS; t++) {
            TaskOp ops[3];
            ops[0] = wg_make_op(OP_ACQUIRE, WG_SHARED_RESOURCE, 0);
            ops[1] = wg_make_op(OP_WORK, WG_SHARED_RESOURCE, WG_WORK_LIGHT);
            ops[2] = wg_make_op(OP_RELEASE, WG_SHARED_RESOURCE, 0);

            const int err = wg_push_locked(wg, UNINITIALIZED_OWNER_ID, ops, 3);
            if (err != 0) {
                return err;
            }
        }
    }

    return 0;
}

static int wg_generate_scenario(WorkloadGenerator* wg, int (*build)(WorkloadGenerator*)) {
    if (wg == NULL) {
        return EINVAL;
    }

    int err = pthread_mutex_lock(&wg->queueLock);
    if (err != 0) {
        return err;
    }

    wg_reset_locked(wg);
    err = build(wg);

    int unlock_err = pthread_mutex_unlock(&wg->queueLock);
    if (err != 0) {
        return err;
    }

    return unlock_err;
}

WorkloadGenerator* wg_init(ResourceManager* rm) {
    if (rm == NULL) {
        return NULL;
    }

    WorkloadGenerator* wg = malloc(sizeof(WorkloadGenerator));
    if (wg == NULL) {
        return NULL;
    }

    wg->rm = rm;
    wg->adversarialMode = false;
    wg->task_count = 0;

    if (pthread_mutex_init(&wg->queueLock, NULL) != 0) {
        //no dynamic members built yet, only the block itself to release
        free(wg);
        return NULL;
    }

    return wg;
}

int wg_destroy(WorkloadGenerator* wg) {
    if (wg == NULL) {
        return EINVAL;
    }

    const int err = pthread_mutex_destroy(&wg->queueLock);
    if (err != 0) {
        return err;
    }

    free(wg);
    return 0;
}

WorkloadTask* wg_fetch_next(WorkloadGenerator* wg, int thread_id) {
    if (wg == NULL) {
        return NULL;
    }

    if (thread_id != UNINITIALIZED_OWNER_ID && (thread_id < 0 || thread_id >= MAX_THREADS)) {
        return NULL;
    }

    WorkloadTask* found = NULL;

    int err = pthread_mutex_lock(&wg->queueLock);
    if (err != 0) {
        return NULL;
    }

    for (int i = 0; i < wg->task_count && found == NULL; i++) {
        WorkloadTask* task = &wg->tasks[i];

        if (task->consumed) {
            continue;
        }

        if (task->thread_id != UNINITIALIZED_OWNER_ID && task->thread_id != thread_id) {
            continue;
        }

        task->consumed = true;
        found = task;
    }

    err = pthread_mutex_unlock(&wg->queueLock);
    if (err != 0) {
        found = NULL;
    }

    return found;
}

int wg_generate_deadlock(WorkloadGenerator* wg) {
    return wg_generate_scenario(wg, wg_build_deadlock);
}

int wg_generate_livelock(WorkloadGenerator* wg) {
    return wg_generate_scenario(wg, wg_build_livelock);
}

int wg_generate_starvation(WorkloadGenerator* wg) {
    return wg_generate_scenario(wg, wg_build_starvation);
}

int wg_generate_low_traffic(WorkloadGenerator* wg) {
    return wg_generate_scenario(wg, wg_build_low_traffic);
}

int wg_generate_high_traffic(WorkloadGenerator* wg) {
    return wg_generate_scenario(wg, wg_build_high_traffic);
}
