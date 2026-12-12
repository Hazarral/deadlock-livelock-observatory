#include <stdio.h>

#include "obs_log.h"

int main(void) {
    if (obs_log_init("observatory.jsonl", true) != 0) {
        fprintf(stderr, "Could not open observatory.jsonl\n");
    }

    printf("Welcome to Deadlock-Livelock Observatory :3\n");

    obs_log_close();
    return 0;
}
