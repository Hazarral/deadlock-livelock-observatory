#ifndef DEADLOCK_LIVELOCK_OBSERVATORY_WORKER_H
#define DEADLOCK_LIVELOCK_OBSERVATORY_WORKER_H

#include <stdbool.h>
#include <pthread.h>

#include "workload_generator.h"

typedef struct Worker {
    int thread_id;
    WorkloadGenerator* generator;
    int retry;
    int yield;
    pthread_t thread;
    bool has_made_progress;
    int acquires; // time a thread at resource
    long work_units_done; //completed `work 1` units
    int ops_done; //completed task operations
    int tasks_completed; //tasks that ran to completion
    long wait_since_ms; //clock time when this thread started waiting for a resource, 0 = not waiting
    long finished_at_us; //clock time (microseconds) when the thread ended, 0 = still running
    bool started;
    bool running;
    bool finished; //true once the thread has left worker_run, whatever the reason
} Worker;

// allocates a worker, returns NULL on failure, release it with worker_destroy
Worker* worker_init(int thread_id, WorkloadGenerator* generator);
int worker_start(Worker* worker);
int worker_run(Worker* worker);
int worker_stop(Worker* worker);
int worker_destroy(Worker* worker);

#endif //DEADLOCK_LIVELOCK_OBSERVATORY_WORKER_H
