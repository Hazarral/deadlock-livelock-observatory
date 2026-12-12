#ifndef WFG_H
#define WFG_H

#include <stdbool.h>
#include <stddef.h>
#include <pthread.h>

#include "constants.h"

typedef struct WaitForGraph {
    //adj[owner][waiter] = 1 means the waiter is waiting for owner
    bool adj[MAX_THREADS][MAX_THREADS];
    //mutex protecting graph operations
    //basically protecting it from concurrent access
    pthread_mutex_t wfgLock;
} WaitForGraph;

//initialize and destroy graph
WaitForGraph* wfg_init(void);
int wfg_destroy(WaitForGraph* wfg);

//dependency management
int wfg_add_dependency(WaitForGraph* wfg, int waiter_tid, int owner_tid);
int wfg_remove_dependency(WaitForGraph* wfg, int waiter_tid, int owner_tid);
int wfg_clear(WaitForGraph* wfg, int waiter_tid); //clearing the waiter

//deadlock detection
int wfg_detect_cycle(WaitForGraph* wfg, int* cycle_path, int* path_length, int path_capacity);

//Logs the current adjacency list and a consistency result.
void wfg_log_adjacency(WaitForGraph* wfg);

//Checks structural invariants of the graph:
//- no thread waits for itself
//- at most one owner per waiting thread (the manager blocks on one resource at a time)
//Returns 0 when consistent, otherwise EINVAL and a description in error.
int wfg_check_consistency(WaitForGraph* wfg, char* error, size_t error_size);
#endif // WFG_H
