#ifndef WFG_H
#define WFG_H

#include <stdbool.h>
#include <pthread.h>
#include <constants.h>

//tid = thread id

typedef struct WaitForGraph {
    //adj[i][j] = true means tid = i (waiter) is waiting for tid = j (owner)
    bool adj[MAX_THREADS][MAX_THREADS];
    //mutex protecting graph operations
    //basically protecting it from concurrent access
    pthread_mutex_t wfgLock;
} WaitForGraph;

//initialize and destroy graph
void wfg_init(WaitForGraph* wfg);
void wfg_destroy(WaitForGraph* wfg);

//dependency management
void wfg_add_dependency(WaitForGraph* wfg, int waiter_tid, int owner_tid);
void wfg_remove_dependency(WaitForGraph* wfg, int waiter_tid, int owner_tid);
void wfg_clear(WaitForGraph* wfg, int waiter_tid); //clearing the waiter

//deadlock detection
bool wfg_detect_cycle(WaitForGraph* wfg, int* cycle_path, int* path_length, int path_capacity);

#endif // WFG_H
