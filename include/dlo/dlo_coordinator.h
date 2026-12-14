#ifndef DLO_COORDINATOR_H
#define DLO_COORDINATOR_H

#include <stdio.h>

struct RunnerOptions;

int coordinator_run(
    FILE* input,
    const struct RunnerOptions* options
);

#endif