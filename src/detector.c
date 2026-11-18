#include "detector.h"

#include <stdlib.h>
#include <string.h>
#include <errno.h>

Detector* detector_init(WaitForGraph* wfg) {
    if (wfg == NULL) return NULL;
    Detector* d = malloc(sizeof(Detector));
    if (d == NULL) return NULL;
    d->wfg = wfg;
    memset(d->waiting_polls, 0, sizeof(d->waiting_polls));
    return d;
}

int detector_destroy(Detector* d) {
    if (d == NULL) return EINVAL;
    free(d);
    return 0;
}

// i'm just reuse the DFS already written in wfg.c
int detector_detect_deadlock(Detector* d, int* cycle_path, int* path_length, int capacity) {
    if (d == NULL) return EINVAL;
    return wfg_detect_cycle(d->wfg, cycle_path, path_length, capacity);
}

// livelock
// the worker is active (retry / yield keep growing) yet has not progressed
// worker.c does retry++ and yield++ on a failed acquire, yield = 0 on a successful one
// and has_made_progress = true only when a whole task completes
int detector_detect_livelock(const Worker* worker, int retry_threshold) {
    if (worker == NULL || retry_threshold <= 0) return 0;
    return worker->retry >= retry_threshold
        && worker->yield  >= retry_threshold   // still failing right now, not just in the past
        && !worker->has_made_progress;
}

// starvation
// a thread keeps waiting on someone, poll after poll
// adj[owner][waiter] is true  =>  waiter has an outgoing wait edge
int detector_detect_starvation(Detector* d, int poll_threshold, int* starved, int capacity) {
    if (d == NULL || starved == NULL || poll_threshold <= 0) return 0;

    int count = 0;
    pthread_mutex_lock(&d->wfg->wfgLock);       // adj must not be read unlocked
    for (int t = 0; t < MAX_THREADS; t++) {
        bool waiting = false;
        for (int owner = 0; owner < MAX_THREADS && !waiting; owner++) {
            waiting = d->wfg->adj[owner][t];
        }
        d->waiting_polls[t] = waiting ? d->waiting_polls[t] + 1 : 0;

        if (d->waiting_polls[t] >= poll_threshold && count < capacity) {
            starved[count++] = t;
        }
    }
    pthread_mutex_unlock(&d->wfg->wfgLock);
    return count;
}