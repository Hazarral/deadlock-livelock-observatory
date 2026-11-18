#ifndef WORKLOAD_GENERATOR_H
#define WORKLOAD_GENERATOR_H

#include <stdbool.h>
#include <pthread.h>

#include "resource_manager.h"

#define MAX_TASK_OPS (16) // example, change it later

#define WG_ACTIVE_THREADS   (4)
#define WG_CYCLES           (4)
#define WG_WORK_HEAVY       (8)
#define WG_WORK_LIGHT       (1)
#define WG_SHARED_RESOURCE  (0)
#define WG_LOW_RESOURCE_BASE (1)
#define MAX_SCENARIO_TASKS  (256)

//one step inside a task
typedef enum {
    OP_ACQUIRE, //take a resource through the ResourceManager
    OP_WORK,    //hold the acquired resource while doing work units
    OP_RELEASE  //give the resource back
} TaskOpType;

typedef struct {
    TaskOpType type;
    int resource_id;
    int work_units;
} TaskOp;

typedef struct {
    int thread_id; //target worker, -1 means any worker may run it
    bool consumed;
    TaskOp ops[MAX_TASK_OPS];
    int op_count;
} WorkloadTask;

typedef struct WorkloadGenerator {
    ResourceManager* rm;
    bool adversarialMode;

    WorkloadTask tasks[MAX_SCENARIO_TASKS];
    int task_count;

    pthread_mutex_t queueLock;
} WorkloadGenerator;

WorkloadGenerator* wg_init(ResourceManager* rm);

int wg_destroy(WorkloadGenerator* wg);

// pop the next task for the requesting thread: first unconsumed task whose
// thread_id matches the caller or -1, it gets marked consumed,
// NULL when no matching work is left, thread_id -1 accepts any-only tasks
WorkloadTask* wg_fetch_next(WorkloadGenerator* wg, int thread_id);

// deadlock:   every worker holds its own resource, then asks for the next one
// livelock:   workers pass one shared resource around in rapid churn
// starvation: worker 0 holds the shared resource long, the rest fight for scraps
// low/high traffic: unique resources vs maximum contention on one resource
int wg_generate_deadlock(WorkloadGenerator* wg);
int wg_generate_livelock(WorkloadGenerator* wg);
int wg_generate_starvation(WorkloadGenerator* wg);
int wg_generate_low_traffic(WorkloadGenerator* wg);
int wg_generate_high_traffic(WorkloadGenerator* wg);

#endif // WORKLOAD_GENERATOR_H
