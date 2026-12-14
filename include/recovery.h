#ifndef RECOVERY_H
#define RECOVERY_H

#include "resource_manager.h"

//The RecoveryEngine breaks a deadlock by cancelling one thread of the cycle
//(cancelVictim in architecture.md). The victim notices inside its wait, releases
//everything it holds and ends, which lets the rest of the cycle continue.
typedef struct RecoveryEngine {
    ResourceManager* rm; //not owned
} RecoveryEngine;

//NULL if rm is NULL or allocation fails
RecoveryEngine* recovery_init(ResourceManager* rm);
int recovery_destroy(RecoveryEngine* engine);

//The thread of the cycle that holds the fewest resources, the highest id on a tie
//cycle may repeat its first thread at the end, as wfg_detect_cycle returns it
//-1 if there is nothing to choose from
int recovery_select_victim(RecoveryEngine* engine, const int* cycle, int length);

//0, or EINVAL for a NULL engine or a thread id outside [0, MAX_THREADS)
int recovery_cancel_victim(RecoveryEngine* engine, int thread_id);

#endif //RECOVERY_H
