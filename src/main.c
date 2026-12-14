#define _POSIX_C_SOURCE 200809L

#include <unistd.h>
#include "loader.h"

int main(int argc, char* argv[]) {
    bool logging_enabled = false;
    bool detector_enabled = false;

    int opt;
    while ((opt = getopt(argc, argv, "ld")) != -1) {
        switch (opt) {
            case 'l':
                logging_enabled = true;
                break;
            case 'd':
                detector_enabled = true;
                break;
            default:
                return 1;
        }
    }

    run_deadlock_livelock_observatory(logging_enabled, detector_enabled);
    return 0;
}