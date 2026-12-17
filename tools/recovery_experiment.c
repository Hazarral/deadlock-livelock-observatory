//Throughput-loss and recovery-cost experiment.
//Runs each config many times, round-robin, and reports delivered-work
//throughput, completion, recovery time and lost work per config.
//
//Usage: recovery_experiment <runs> <name>=<scenario.dlo>[@recover] [...]
//Example:
//  recovery_experiment 30 baseline=scenarios/circular_baseline.dlo \
//      deadlock_recovered=scenarios/circular_blocking.dlo@recover \
//      avoidance=scenarios/circular_avoidance.dlo
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dlo/dlo_parser.h"
#include "dlo/dlo_runner.h"
#include "obs_log.h"

#define MAX_CONFIGS 8
#define MAX_RUNS 1000

typedef struct Config {
    char name[64];
    char path[512];
    char* text;
    bool recover;
} Config;

typedef struct Sample {
    RunnerOutcome outcome;
    long work_us;
    long work_done;
    long work_total;
    double completion;
    double throughput;
    long detection_ms;
    long recovery_us;
    long elapsed_ms;
    int victims;
    int tasks_completed;
    int workers;
    bool abandoned;
} Sample;

static char* read_file(const char* path) {
    FILE* f = fopen(path, "rb");
    if (f == NULL) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    if (size < 0) {
        fclose(f);
        return NULL;
    }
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

static int compare_double(const void* a, const void* b) {
    double x = *(const double*)a, y = *(const double*)b;
    return (x > y) - (x < y);
}

static double median_long(long* values, int n) {
    qsort(values, (size_t)n, sizeof(long), compare_long);
    if (n % 2 == 1) return (double)values[n / 2];
    return (values[n / 2 - 1] + values[n / 2]) / 2.0;
}

static double median_double(double* values, int n) {
    qsort(values, (size_t)n, sizeof(double), compare_double);
    if (n % 2 == 1) return values[n / 2];
    return (values[n / 2 - 1] + values[n / 2]) / 2.0;
}

static bool parse_config(const char* token, Config* config) {
    char buffer[1024];
    if (strlen(token) >= sizeof(buffer)) return false;
    strcpy(buffer, token);

    size_t len = strlen(buffer);
    const char* suffix = "@recover";
    size_t suffix_len = strlen(suffix);
    config->recover = false;
    if (len > suffix_len && strcmp(buffer + len - suffix_len, suffix) == 0) {
        config->recover = true;
        buffer[len - suffix_len] = '\0';
    }

    char* eq = strchr(buffer, '=');
    if (eq == NULL) return false;
    *eq = '\0';
    const char* name = buffer;
    const char* path = eq + 1;
    if (name[0] == '\0' || path[0] == '\0') return false;
    if (strlen(name) >= sizeof(config->name) || strlen(path) >= sizeof(config->path)) return false;

    strcpy(config->name, name);
    strcpy(config->path, path);
    return true;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <runs> <name>=<scenario.dlo>[@recover] [...]\n", argv[0]);
        return 1;
    }
    int runs = atoi(argv[1]);
    if (runs < 1 || runs > MAX_RUNS) {
        fprintf(stderr, "runs must be between 1 and %d\n", MAX_RUNS);
        return 1;
    }
    int config_count = argc - 2;
    if (config_count > MAX_CONFIGS) {
        fprintf(stderr, "at most %d configs\n", MAX_CONFIGS);
        return 1;
    }

    Config configs[MAX_CONFIGS];
    memset(configs, 0, sizeof(configs));
    for (int c = 0; c < config_count; c++) {
        if (!parse_config(argv[c + 2], &configs[c])) {
            fprintf(stderr, "Bad config '%s' (expected name=path[@recover])\n", argv[c + 2]);
            return 1;
        }
        configs[c].text = read_file(configs[c].path);
        if (configs[c].text == NULL) {
            fprintf(stderr, "Cannot read %s\n", configs[c].path);
            return 1;
        }
    }

    static Sample samples[MAX_CONFIGS][MAX_RUNS];
    obs_log_init(NULL, false);
    obs_log_enable(false);

    printf("run,config,outcome,work_us,work_done,work_total,completion_ratio,throughput,"
           "detection_latency_ms,recovery_us,victims,tasks_completed,workers,elapsed_ms,abandoned\n");

    for (int run = 1; run <= runs; run++) {
        for (int c = 0; c < config_count; c++) {
            Parser parser;
            parser_init(&parser, configs[c].text);
            Scenario* scenario = NULL;
            if (parser_next_scenario(&parser, &scenario) != PARSE_PASS || scenario == NULL) {
                fprintf(stderr, "Cannot parse %s\n", configs[c].path);
                return 1;
            }

            RunnerOptions options = runner_default_options();
            options.recover = configs[c].recover;
            RunnerResult result;
            if (runner_run(scenario, &options, &result, true) != 0) {
                fprintf(stderr, "Run %d (%s) could not start\n", run, configs[c].name);
                return 1;
            }

            Sample s;
            memset(&s, 0, sizeof(s));
            s.outcome = result.outcome;
            s.work_us = result.work_us;
            s.work_done = result.work_units_done;
            s.work_total = result.work_units_total;
            s.completion = s.work_total > 0 ? (double)s.work_done / (double)s.work_total : 0.0;
            s.throughput = result.work_us > 0 ? (double)s.work_done / ((double)result.work_us / 1e6) : -1.0;
            s.detection_ms = result.detection_latency_ms;
            s.recovery_us = result.recovery_us;
            s.elapsed_ms = result.elapsed_ms;
            s.victims = result.victim_count;
            s.tasks_completed = result.tasks_completed;
            s.workers = result.worker_count;
            s.abandoned = result.abandoned;
            samples[c][run - 1] = s;

            printf("%d,%s,%s,%ld,%ld,%ld,%.3f,%.3f,%ld,%ld,%d,%d,%d,%ld,%s\n",
                   run, configs[c].name, runner_outcome_name(result.outcome),
                   s.work_us, s.work_done, s.work_total, s.completion, s.throughput,
                   s.detection_ms, s.recovery_us, s.victims, s.tasks_completed, s.workers,
                   s.elapsed_ms, s.abandoned ? "true" : "false");

            //Abandoned engines still have stuck threads inside, keep the scenario alive too
            if (!result.abandoned) scenario_destroy(scenario);
        }
    }

    printf("#\n");
    printf("# config               runs unsettled median_work_us median_throughput completion_ratio "
           "throughput_loss_pct median_recovery_us victims median_work_lost median_detection_ms median_elapsed_ms\n");

    double baseline_throughput = -1.0;
    for (int c = 0; c < config_count; c++) {
        long work_us[MAX_RUNS];
        double throughput[MAX_RUNS];
        double completion[MAX_RUNS];
        long work_lost[MAX_RUNS];
        long detection[MAX_RUNS];
        long recovery[MAX_RUNS];
        long elapsed[MAX_RUNS];
        int n_work_us = 0, n_throughput = 0, n_detection = 0, n_recovery = 0;
        int unsettled = 0;
        int victims_total = 0;

        for (int r = 0; r < runs; r++) {
            const Sample* s = &samples[c][r];
            elapsed[r] = s->elapsed_ms;
            completion[r] = s->completion;
            work_lost[r] = s->work_total - s->work_done;
            victims_total += s->victims;
            if (s->work_us >= 0) {
                work_us[n_work_us++] = s->work_us;
            } else {
                unsettled++;
            }
            if (s->throughput >= 0) throughput[n_throughput++] = s->throughput;
            if (s->detection_ms >= 0) detection[n_detection++] = s->detection_ms;
            if (s->victims > 0) recovery[n_recovery++] = s->recovery_us;
        }

        double med_work_us = n_work_us > 0 ? median_long(work_us, n_work_us) : -1.0;
        double med_throughput = n_throughput > 0 ? median_double(throughput, n_throughput) : -1.0;
        double med_completion = median_double(completion, runs);
        double med_lost = median_long(work_lost, runs);
        double med_detection = n_detection > 0 ? median_long(detection, n_detection) : -1.0;
        double med_recovery = n_recovery > 0 ? median_long(recovery, n_recovery) : -1.0;
        double med_elapsed = median_long(elapsed, runs);

        if (c == 0) baseline_throughput = med_throughput;

        char work_us_text[32], throughput_text[32], loss_text[32], detection_text[32],
             recovery_text[32], elapsed_text[32];
        if (med_work_us >= 0) snprintf(work_us_text, sizeof(work_us_text), "%.0f", med_work_us);
        else strcpy(work_us_text, "n/a");
        if (med_throughput >= 0) snprintf(throughput_text, sizeof(throughput_text), "%.1f", med_throughput);
        else strcpy(throughput_text, "n/a");
        if (baseline_throughput > 0 && med_throughput >= 0) {
            snprintf(loss_text, sizeof(loss_text), "%.1f%%",
                     (1.0 - med_throughput / baseline_throughput) * 100.0);
        } else {
            strcpy(loss_text, "n/a");
        }
        if (med_detection >= 0) snprintf(detection_text, sizeof(detection_text), "%.0f", med_detection);
        else strcpy(detection_text, "n/a");
        if (med_recovery >= 0) snprintf(recovery_text, sizeof(recovery_text), "%.0f", med_recovery);
        else strcpy(recovery_text, "n/a");
        snprintf(elapsed_text, sizeof(elapsed_text), "%.0f", med_elapsed);

        printf("# %-20s %4d %9d %14s %17s %16.3f %19s %18s %7d %16.0f %19s %16s\n",
               configs[c].name, runs, unsettled, work_us_text, throughput_text,
               med_completion, loss_text, recovery_text, victims_total, med_lost,
               detection_text, elapsed_text);
    }
    printf("# throughput = work_done / (work_us / 1e6) in completed work units per second\n");
    printf("# throughput_loss_pct = (1 - median_throughput / baseline_median_throughput) * 100\n");
    printf("# work_lost = work_total - work_done; completion_ratio = work_done / work_total\n");

    obs_log_enable(true); //obs_log_close does nothing while logging is off
    obs_log_close();
    for (int c = 0; c < config_count; c++) free(configs[c].text);
    return 0;
}
