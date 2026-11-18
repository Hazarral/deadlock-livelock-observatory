#include "wfg.h"

#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>

//refer to: https://www.geeksforgeeks.org/dsa/depth-first-search-or-dfs-for-a-graph/
static bool dfs(WaitForGraph* wfg, int current, int* visited, int* in_stack, int* path, int* path_length, int path_capacity) {
    visited[current] = true;
    in_stack[current] = true;

    //add the current thread into path if there are spaces to do so
    if (*path_length < path_capacity) {
        path[*path_length] = current;
        (*path_length)++;
    }

    //according to wfg.h, adj[owner][waiter] = true means waiter is waiting for owner
    //in this function current is the waiter and we have to find the owners which current is waiting for

    for (int owner = 0; owner < MAX_THREADS; owner++) {
        if (wfg->adj[owner][current]) { // current -> owner
            if (!visited[owner]) {
                //if owner hasn't been visited yet, continue to dfs
                if (dfs(wfg, owner, visited, in_stack, path, path_length, path_capacity)) {
                    return true;
                }
            } else if (in_stack[owner]) {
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
    in_stack[current] = false;
    if (*path_length > 0) {
        (*path_length)--;
    }
    return false;
}

WaitForGraph* wfg_init(void) {
    //memory allocating
    WaitForGraph* wfg = (WaitForGraph*)malloc(sizeof(WaitForGraph));
    if (wfg == NULL) {
        return NULL;
    }

    //matrix init
    memset(wfg->adj, false, sizeof(wfg->adj));

    //mutex generation, if error occurs, then free newly allocated memory
    if (pthread_mutex_init(&wfg->wfgLock, NULL) != 0) {
        free(wfg);
        return NULL;
    }
    return wfg;
}

int wfg_destroy(WaitForGraph* wfg) {
    if (wfg == NULL) return EINVAL;
    int err = pthread_mutex_destroy(&wfg->wfgLock);
    if (err != 0) {
        return err;
    }
    free(wfg);
    return 0;
}

int wfg_add_dependency(WaitForGraph* wfg, int waiter_tid, int owner_tid) {
    if (wfg == NULL || waiter_tid < 0 || waiter_tid >= MAX_THREADS || owner_tid < 0 || owner_tid >= MAX_THREADS) return EINVAL;

    int err = pthread_mutex_lock(&wfg->wfgLock);
    if (err != 0) {
        return err;
    }

    wfg->adj[owner_tid][waiter_tid] = true;

    err = pthread_mutex_unlock(&wfg->wfgLock);
    if (err != 0) {
        return err;
    }

    return 0;
}

int wfg_remove_dependency(WaitForGraph* wfg, int waiter_tid, int owner_tid) {
    if (wfg == NULL || waiter_tid < 0 || waiter_tid >= MAX_THREADS || owner_tid < 0 || owner_tid >= MAX_THREADS) return EINVAL;

    int err = pthread_mutex_lock(&wfg->wfgLock);
    if (err != 0) {
        return err;
    }

    wfg->adj[owner_tid][waiter_tid] = false;

    err = pthread_mutex_unlock(&wfg->wfgLock);
    if (err != 0) {
        return err;
    }

    return 0;
}

int wfg_clear(WaitForGraph* wfg, int waiter_tid) {
    if (wfg == NULL || waiter_tid < 0 || waiter_tid >= MAX_THREADS) return EINVAL;

    int err = pthread_mutex_lock(&wfg->wfgLock);
    if (err != 0) {
        return err;
    }

    //waiter thread shall give up waiting for resources
    for (int owner = 0; owner < MAX_THREADS; owner++) {
        wfg->adj[owner][waiter_tid] = false;
    }

    err = pthread_mutex_unlock(&wfg->wfgLock);
    if (err != 0) {
        return err;
    }

    return 0;
}

int wfg_detect_cycle(WaitForGraph* wfg, int* cycle_path, int* path_length, int path_capacity) {
    //validating
    if (wfg == NULL || cycle_path == NULL || path_length == NULL || path_capacity <= 0) return 0;

    int visited[MAX_THREADS] = {false};
    int in_stack[MAX_THREADS] = {false};
    *path_length = 0;

    //lock or else it would be affected by other threads
    int err = pthread_mutex_lock(&wfg->wfgLock);
    if (err != 0) {
        return err;
    }
    for (int i = 0; i < MAX_THREADS; i++) {
        if (!visited[i]) {
            *path_length = 0; //resetting to 0 for every single new DFS

            if (dfs(wfg, i, visited, in_stack, cycle_path, path_length, path_capacity)) {
                if (pthread_mutex_unlock(&wfg->wfgLock) != 0) {
                    return EINVAL;
                }
                return EDEADLK; //deadlock occurs
            }
        }
    }
    err = pthread_mutex_unlock(&wfg->wfgLock);
    if (err != 0) {
        *path_length = 0;
        return err;
    }

    return 0; //deadlock doesn't occur
}
