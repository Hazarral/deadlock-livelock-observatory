//Instrumentation overhead experiment (issue #23, section 2.2)
//Runs the same scenario under three configurations and compares how long the workload takes:
//  baseline  : detector off, logging off  (the wait-for graph and counters stay on, they cannot be disabled)
//  detection : detector on,  logging off
//  full      : detector on,  logging on   (JSONL file, no console)
//The configurations take turns run by run (A, B, C, A, B, C, ...), so a slow moment of the
//machine affects all three equally instead of one of them.
//The time measured is result.work_us: from the start until the last thread finished,
//exact to the microsecond, not rounded to the detector's polling interval.
//Use a scenario that always completes: with the detector off a deadlock would only end at the timeout.
//Usage: overhead_experiment <scenario.dlo> [runs] [log_path]
#include <stdio.h>
#include <stdlib.h>

#include "dlo/dlo_parser.h"
#include "dlo/dlo_runner.h"
#include "obs_log.h"

#define CONFIG_COUNT 3
#define MAX_RUNS 1000

typedef struct Config {
    const char* name;
    bool detector;
    bool logging;
} Config;

static const Config configs[CONFIG_COUNT] = {
    { "baseline",  false, false },
    { "detection", true,  false },
    { "full",      true,  true  },
};

static char* read_file(const char* path) {
    FILE* f = fopen(path, "rb");
    if (f == NULL) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    char* text = calloc((size_t)size + 1, 1);
    if (text != NULL && fread(text, 1, (size_t)size, f) != (size_t)size) {
        free(text);
        text = NULL;
    }
    fclose(f);
    return text;
}

static int compare_long(const void* a, const void* b) {
    long x = *(const long*)a, y = *(const long*)b;
    return (x > y) - (x < y);
}

//Median of a sorted array
static double median(const long* sorted, int n) {
    if (n % 2 == 1) return (double)sorted[n / 2];
    return (sorted[n / 2 - 1] + sorted[n / 2]) / 2.0;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <scenario.dlo> [runs] [log_path]\n", argv[0]);
        return 1;
    }
    int runs = argc > 2 ? atoi(argv[2]) : 10;
    const char* log_path = argc > 3 ? argv[3] : "overhead_log.jsonl";
    if (runs < 1 || runs > MAX_RUNS) {
        fprintf(stderr, "runs must be between 1 and %d\n", MAX_RUNS);
        return 1;
    }

    char* text = read_file(argv[1]);
    if (text == NULL) {
        fprintf(stderr, "Cannot read %s\n", argv[1]);
        return 1;
    }
    if (obs_log_init(log_path, false) != 0) {
        fprintf(stderr, "Cannot open log file %s\n", log_path);
        return 1;
    }

    static long times[CONFIG_COUNT][MAX_RUNS];
    int counted[CONFIG_COUNT] = { 0 };
    int skipped[CONFIG_COUNT] = { 0 };

    printf("run,config,outcome,work_us\n");
    for (int run = 1; run <= runs; run++) {
        for (int c = 0; c < CONFIG_COUNT; c++) {
            Parser parser;
            parser_init(&parser, text);
            Scenario* scenario = NULL;
            parser_next_scenario(&parser, &scenario);
            if (scenario == NULL) {
                fprintf(stderr, "Cannot parse %s\n", argv[1]);
                return 1;
            }

            obs_log_enable(configs[c].logging);
            RunnerResult result;
            if (runner_run(scenario, NULL, &result, configs[c].detector) != 0) {
                fprintf(stderr, "Run %d (%s) could not start\n", run, configs[c].name);
                return 1;
            }
            obs_log_enable(false);

            printf("%d,%s,%s,%ld\n", run, configs[c].name, runner_outcome_name(result.outcome), result.work_us);

            //Only fully completed runs are comparable
            if (result.outcome == RUNNER_COMPLETED && result.work_us >= 0) {
                times[c][counted[c]++] = result.work_us;
            } else {
                skipped[c]++;
            }
            if (!result.abandoned) scenario_destroy(scenario);
        }
    }

    printf("#\n# %-10s %5s %8s %12s %12s %12s %10s\n", "config", "runs", "skipped", "median_us", "min_us", "max_us", "overhead");
    double base = -1;
    for (int c = 0; c < CONFIG_COUNT; c++) {
        if (counted[c] == 0) {
            printf("# %-10s %5d %8d %12s %12s %12s %10s\n", configs[c].name, 0, skipped[c], "n/a", "n/a", "n/a", "n/a");
            continue;
        }
        qsort(times[c], (size_t)counted[c], sizeof(long), compare_long);
        double med = median(times[c], counted[c]);
        if (c == 0) base = med;
        char overhead[32] = "-";
        if (c > 0 && base > 0) {
            snprintf(overhead, sizeof(overhead), "%+.1f%%", (med - base) / base * 100.0);
        }
        printf("# %-10s %5d %8d %12.0f %12ld %12ld %10s\n", configs[c].name, counted[c], skipped[c],
               med, times[c][0], times[c][counted[c] - 1], overhead);
    }
    printf("# overhead = (median - baseline median) / baseline median\n");

    obs_log_enable(true); //obs_log_close does nothing while logging is off
    obs_log_close();
    free(text);
    return 0;
}
