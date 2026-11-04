#include <stdio.h>
#include <string.h>
#include "wfg.h"

//will implement later

//refer to: https://www.geeksforgeeks.org/dsa/depth-first-search-or-dfs-for-a-graph/
static bool dfs(WaitForGraph* wfg, int current, int* visited, int* in_stack, int* path, int* path_length, int path_capacity) {
    visited[current] = 1;
    in_stack[current] = 1;

    //add the current thread into path if there are spaces to do so
    if (*path_length < path_capacity) {
        path[*path_length] = current;
        (*path_length)++;
    }

    //according to wfg.h, adj[owner][waiter] = 1 means waiter is waiting for owner
    //in this function current is the waiter and we have to find the owners which current is waiting for

    for (int owner = 0; owner < MAX_THREADS; owner++) {
        if (wfg->adj[owner][current] == 1) { // current -> owner
            if (visited[owner] == 0) {
                //if owner hasn't been visited yet, continue to dfs
                if (dfs(wfg, owner, visited, in_stack, path, path_length, path_capacity)) {
                    return true;
                }
            } else if (in_stack[owner] == 1) {
                //if found the owner in stack, record it into path
                int start = 0;
                while (start < *path_length && path[start] != owner) {
                    start++;
                }
                int cycle_length = *path_length - start;
                if (cycle_length + 1 <= path_capacity) {
                    memmove(path, path + start,
                            cycle_length * sizeof(int));
                    path[cycle_length] = owner;
                    *path_length = cycle_length + 1;
                }
                return true;
            }
        }
    }

    //backtracking, deleting thread from stack and path
    in_stack[current] = 0;
    if (*path_length > 0) {
        (*path_length)--;
    }
    return false;
}

bool wfg_init(WaitForGraph* wfg) {
    if (wfg == NULL) {
        return false;
    }
    //setting adj matrix to 0
    memset(wfg->adj, 0, sizeof(wfg->adj));
    //mutex generation (for protection of course)
    if (pthread_mutex_init(&wfg->wfgLock, NULL) != 0) {
        printf("pthread_mutex_init error\n");
        return false;
    }
    return true;
}
void wfg_destroy(WaitForGraph* wfg) {
    if (wfg == NULL) return;
    if (pthread_mutex_destroy(&wfg->wfgLock) != 0) {
        printf("pthread_mutex_destroy error\n");
    }
}

void wfg_add_dependency(WaitForGraph* wfg, int waiter_tid, int owner_tid) {
    if (wfg == NULL || waiter_tid < 0 || waiter_tid >= MAX_THREADS || owner_tid < 0 || owner_tid >= MAX_THREADS) return;

    if (pthread_mutex_lock(&wfg->wfgLock) != 0) {
        printf("pthread_mutex_lock error\n");
        return;
    }
    wfg->adj[owner_tid][waiter_tid] = 1;
    if (pthread_mutex_unlock(&wfg->wfgLock) != 0) {
        printf("pthread_mutex_unlock error\n");
        return;
    }
}
void wfg_remove_dependency(WaitForGraph* wfg, int waiter_tid, int owner_tid) {
    if (wfg == NULL || waiter_tid < 0 || waiter_tid >= MAX_THREADS || owner_tid < 0 || owner_tid >= MAX_THREADS) return;

    if (pthread_mutex_lock(&wfg->wfgLock) != 0) {
        printf("pthread_mutex_lock error\n");
        return;
    }
    wfg->adj[owner_tid][waiter_tid] = 0;
    if (pthread_mutex_unlock(&wfg->wfgLock) != 0) {
        printf("pthread_mutex_unlock error\n");
        return;
    }
}

void wfg_clear(WaitForGraph* wfg, int waiter_tid) {
    if (wfg == NULL || waiter_tid < 0 || waiter_tid >= MAX_THREADS) return;

    if (pthread_mutex_lock(&wfg->wfgLock) != 0) {
        printf("pthread_mutex_lock error\n");
        return;
    }
    //waiter thread shall give up waiting for resources
    for (int owner = 0; owner < MAX_THREADS; owner++) {
        wfg->adj[owner][waiter_tid] = 0;
    }
    if (pthread_mutex_unlock(&wfg->wfgLock) != 0) {
        printf("pthread_mutex_unlock error\n");
        return;
    }
}
bool wfg_detect_cycle(WaitForGraph* wfg, int* cycle_path, int* path_length, int path_capacity) {
    //validating
    if (wfg == NULL || cycle_path == NULL || path_length == NULL || path_capacity <= 0) return false;

    int visited[MAX_THREADS] = {0};
    int in_stack[MAX_THREADS] = {0};
    *path_length = 0;

    //lock or else it would be affected by other threads
    if (pthread_mutex_lock(&wfg->wfgLock) != 0) {
        printf("pthread_mutex_lock error\n");
        return false;
    }
    for (int i = 0; i < MAX_THREADS; i++) {
        if (visited[i] == 0) {
            *path_length = 0; //resetting to 0 for every single new DFS

            if (dfs(wfg, i, visited, in_stack, cycle_path, path_length, path_capacity)) {
                if (pthread_mutex_unlock(&wfg->wfgLock) != 0) {
                    printf("pthread_mutex_unlock error\n");
                }
                return true; //deadlock occurs
            }
        }
    }

    if (pthread_mutex_unlock(&wfg->wfgLock) != 0) {
        printf("pthread_mutex_unlock error\n");
        *path_length = 0;
        return false;
    }
    return false; //deadlock doesn't occur
}
