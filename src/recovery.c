#include "recovery.h"
#include "obs_log.h"

#include <errno.h>
#include <stdlib.h>

RecoveryEngine* recovery_init(ResourceManager* rm) {
    if (rm == NULL) {
        return NULL;
    }

    RecoveryEngine* engine = malloc(sizeof(RecoveryEngine));
    if (engine == NULL) {
        return NULL;
    }
    engine->rm = rm;
    return engine;
}

int recovery_destroy(RecoveryEngine* engine) {
    if (engine == NULL) {
        return EINVAL;
    }
    free(engine);
    return 0;
}

int recovery_select_victim(RecoveryEngine* engine, const int* cycle, int length) {
    if (engine == NULL || cycle == NULL || length <= 0) {
        return -1;
    }

    //Cancelling the thread with the fewest resources throws away the least work
    int victim = -1;
    size_t victim_held = 0;
    for (int i = 0; i < length; i++) {
        size_t held = rm_held_count(engine->rm, cycle[i]);
        if (victim < 0 || held < victim_held || (held == victim_held && cycle[i] > victim)) {
            victim = cycle[i];
            victim_held = held;
        }
    }
    return victim;
}

int recovery_cancel_victim(RecoveryEngine* engine, int thread_id) {
    if (engine == NULL) {
        return EINVAL;
    }

    //counted first, once cancelled the victim starts releasing
    size_t held = rm_held_count(engine->rm, thread_id);
    int err = rm_cancel(engine->rm, thread_id);
    if (err == 0) {
        obs_log_message("RECOVERY", "cancelled victim, thread id %d, it held %zu resource(s)", thread_id, held);
    }
    return err;
}
