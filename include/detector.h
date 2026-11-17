#ifndef DETECTOR_H
#define DETECTOR_H

#include <pthread.h>
#include <worker.h>

typedef struct Detector {
    WaitForGraph* wfg;
    // counting how many polls in row threads i has been waiting for something
    // made for starvation
    int waiting_polls[MAX_THREADS];
} Detector;

Detector* detector_init(WaitForGraph* wfg);
int detector_destroy(Detector* d);

// returns EDEADLK and fills cycle_path if a cycle exists, 0 otherwise
int detector_detect_deadlock(Detector* d, int* cycle_path, int* path_length, int capacity);

// returns 1 if the worker looks livelocked
int detector_detect_livelock(const Worker* worker, int retry_threshold);

// one call = one poll. Returns how many threads waited for >= poll_threshold polls
int detector_detect_starvation(Detector* d, int poll_threshold, int* starved, int capacity);
#endif // DETECTOR_H
