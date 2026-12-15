//Detection latency experiment
//Runs one scenario many times and reports how long the detector took to notice the problem
//Usage: latency_experiment <scenario.dlo> [runs] [poll_interval_ms]
#include <stdio.h>
#include <stdlib.h>

#include "dlo/dlo_parser.h"
#include "dlo/dlo_runner.h"
#include "obs_log.h"

static char* read_file(const char* path) {
    FILE* f = fopen(path, "rb");
    if (f == NULL) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    char* text = calloc((size_t)size + 1, 1);
    if (text != NULL) fread(text, 1, (size_t)size, f);
    fclose(f);
    return text;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <scenario.dlo> [runs] [poll_interval_ms]\n", argv[0]);
        return 1;
    }
    int runs = argc > 2 ? atoi(argv[2]) : 20;
    int poll = argc > 3 ? atoi(argv[3]) : 10;

    char* text = read_file(argv[1]);
    if (text == NULL) {
        fprintf(stderr, "Cannot read %s\n", argv[1]);
        return 1;
    }
    obs_log_init(NULL, false);

    long min = -1, max = -1, sum = 0;
    int measured = 0;
    printf("run,outcome,latency_ms\n");

    for (int run = 1; run <= runs; run++) {
        Parser parser;
        parser_init(&parser, text);
        Scenario* scenario = NULL;
        parser_next_scenario(&parser, &scenario);
        if (scenario == NULL) {
            fprintf(stderr, "Cannot parse %s\n", argv[1]);
            return 1;
        }

        RunnerOptions options = runner_default_options();
        options.poll_interval_ms = poll;
        RunnerResult result;
        if (runner_run(scenario, &options, &result, true) != 0) {
            fprintf(stderr, "Run %d could not start\n", run);
            return 1;
        }

        long latency = result.detection_latency_ms;
        printf("%d,%s,%ld\n", run, runner_outcome_name(result.outcome), latency);

        if (latency >= 0) {
            if (min < 0 || latency < min) min = latency;
            if (latency > max) max = latency;
            sum += latency;
            measured++;
        }
        //Abandoned engines still have stuck threads inside, so the scenario is kept alive too
        if (!result.abandoned) scenario_destroy(scenario);
    }

    if (measured > 0) {
        printf("# poll=%dms runs=%d detected=%d latency_ms min=%ld avg=%.1f max=%ld\n",
               poll, runs, measured, min, (double)sum / measured, max);
    } else {
        printf("# poll=%dms runs=%d detected=0 (no problem was detected)\n", poll, runs);
    }
    free(text);
    return 0;
}
