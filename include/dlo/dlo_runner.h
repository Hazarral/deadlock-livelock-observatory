#ifndef DLO_RUNNER_H
#define DLO_RUNNER_H

#include <stdbool.h>
#include <stdio.h>

#include "constants.h"
#include "dlo_scenario.h"

/*
 * The runner executes one Scenario on the simulation engine and reports what happened
 * It builds a fresh engine (wait-for graph, resource manager, workload, workers, detector),
 * lets the workers run while it polls the detector, then tears everything down again
 * The Scenario is only read, it is never modified
*/

typedef enum RunnerOutcome {
    RUNNER_COMPLETED, //every thread finished all of its instructions
    RUNNER_DEADLOCK,  //a cycle appeared in the wait-for graph
    RUNNER_LIVELOCK,  //a worker keeps retrying without making progress
    RUNNER_TIMEOUT,   //nothing finished and nothing was detected before the time limit
    RUNNER_ERROR,      //a thread failed, for example by releasing a resource it does not hold
    RUNNER_STARVATION // one thread keeps losing while the others keep working
} RunnerOutcome;

typedef struct RunnerOptions {
    int timeout_ms;       //give up after this long, must be > 0
    int poll_interval_ms; //how often the detector is asked, must be > 0
    int livelock_retries; //retry threshold handed to the livelock detector, must be > 0
    FILE* trace;          //NULL = silent, otherwise [TRACE] lines are written here (verbose mode)
} RunnerOptions;

typedef struct RunnerResult {
    RunnerOutcome outcome;
    int cycle[MAX_THREADS]; //thread ids of the cycle, only meaningful for RUNNER_DEADLOCK
    int cycle_length;
    int starved_thread; // starved thread id 
    long elapsed_ms;
    //true when threads were still blocked at the end, they cannot be interrupted or joined
    //so the engine of this scenario was deliberately left allocated (see runner_run)
    bool abandoned;
} RunnerResult;

//timeout 3000 ms, poll every 10 ms, livelock after 1000 retries, no trace
RunnerOptions runner_default_options(void);

//"completed", "deadlock", "livelock", "timeout" or "error"
const char* runner_outcome_name(RunnerOutcome outcome);

//Runs the scenario and fills result, options == NULL uses runner_default_options
//Returns 0 when the scenario ran to an outcome (even a deadlock is a successful run)
//and an errno value when it could not be run at all:
//  EINVAL  null argument, bad option, or the policy name is not registered
//  E2BIG   a thread has more than MAX_TASK_OPS instructions, or there are more than MAX_THREADS threads
//  ENOMEM  allocation failed
//  or the error of a failing engine call
//A scenario that could not be run never starts any thread
int runner_run(const Scenario* scenario, const RunnerOptions* options, RunnerResult* result);

#endif //DLO_RUNNER_H
