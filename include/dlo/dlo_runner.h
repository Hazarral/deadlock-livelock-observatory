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
    RUNNER_STARVATION, // one thread keeps losing while the others keep working
    RUNNER_RECOVERED   //every deadlock was broken by cancelling a victim, the rest finished
} RunnerOutcome;

typedef struct RunnerOptions {
    int timeout_ms;       //give up after this long, must be > 0
    int poll_interval_ms; //how often the detector is asked, must be > 0
    int livelock_retries; //retry threshold handed to the livelock detector, must be > 0
    bool recover;         //cancel a victim on deadlock instead of ending the run
    //---- Opt-in, all off by default so earlier results stay the same ----
    bool aging;           //aging for retried requests from the start (Lecture 5)
    bool recover_liveness; //livelock: cancel a victim (process termination, Lecture 6)
                           //starvation: switch aging on (Lecture 5)
    int starvation_bypasses; //> 0: a thread only counts as starving once it was passed over
                             //this many times on its request, 0 = the original rule
    FILE* trace;          //NULL = silent, otherwise [TRACE] lines are written here (verbose mode)
} RunnerOptions;

typedef struct RunnerResult {
    RunnerOutcome outcome;
    int cycle[MAX_THREADS]; //thread ids of the cycle, only meaningful for RUNNER_DEADLOCK
    int cycle_length;
    int starved_thread; // starved thread id 
    long detection_latency_ms; //time from the problem starting to it being reported, -1 = no problem found
    int victims[MAX_THREADS]; //cancelled threads, in the order they were cancelled
    int victim_count;
    bool aging_recovery;  //recover_liveness switched aging on to end a starvation
    long recovery_us;     //total time from each cancel until its victim had let go and ended
    long elapsed_ms;      //until the runner noticed the end, rounded up to its polling interval
    long work_us;         //exact time from the start until the last thread finished, -1 if not all finished
    long work_units_total; //sum of `work` units declared by the scenario
    long work_units_done;  //sum of `work` units completed across all workers
    int tasks_completed;   //workers that finished their whole task
    int worker_count;      //worker threads started for the scenario
    //true when threads were still blocked at the end, they cannot be interrupted or joined
    //so the engine of this scenario was deliberately left allocated (see runner_run)
    bool abandoned;
} RunnerResult;

//timeout 3000 ms, poll every 10 ms, livelock after 1000 retries, no recovery, no trace
RunnerOptions runner_default_options(void);

//"completed", "deadlock", "livelock", "timeout", "error", "starvation" or "recovered"
const char* runner_outcome_name(RunnerOutcome outcome);

//Runs the scenario and fills result, options == NULL uses runner_default_options
//Returns 0 when the scenario ran to an outcome (even a deadlock is a successful run)
//and an errno value when it could not be run at all:
//  EINVAL  null argument, bad option, or the policy name is not registered
//  E2BIG   a thread has more than MAX_TASK_OPS instructions, or there are more than MAX_THREADS threads
//  ENOMEM  allocation failed
//  or the error of a failing engine call
//A scenario that could not be run never starts any thread
int runner_run(const Scenario* scenario, const RunnerOptions* options, RunnerResult* result, bool detector_enabled);

#endif //DLO_RUNNER_H
