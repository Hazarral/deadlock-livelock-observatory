#include "dlo/dlo_coordinator.h"
#include "dlo/dlo_parser.h"
#include "dlo/dlo_runner.h"
#include "dlo/dlo_scenario.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// Reads the entire stream into a null-terminated buffer.
static int read_source(FILE* input, char** source) {
    if (input == NULL || source == NULL) {
        return EINVAL;
    }

    *source = NULL;

    size_t capacity = 4096;
    size_t length = 0;
    char* buffer = malloc(capacity);

    if (buffer == NULL) {
        return ENOMEM;
    }

    for (;;) {
        // Always reserve one byte for the null terminator.
        if (capacity - length < 2) {
            if (capacity > SIZE_MAX / 2) {
                free(buffer);
                return EOVERFLOW;
            }

            size_t new_capacity = capacity * 2;
            char* grown = realloc(buffer, new_capacity);

            if (grown == NULL) {
                free(buffer);
                return ENOMEM;
            }

            buffer = grown;
            capacity = new_capacity;
        }

        size_t count = fread(
            buffer + length,
            1,
            capacity - length - 1,
            input
        );

        length += count;

        if (count == 0) {
            if (ferror(input)) {
                int err = errno != 0 ? errno : EIO;
                free(buffer);
                return err;
            }

            if (feof(input)) {
                break;
            }

            free(buffer);
            return EIO;
        }
    }

    buffer[length] = '\0';
    *source = buffer;

    return 0;
}

int coordinator_run(
    FILE* input,
    const RunnerOptions* options
) {
    char* source = NULL;

    int err = read_source(input, &source);
    if (err != 0) {
        return err;
    }

    // Initialize parser against the loaded source.
    Parser parser;
    parser_init(&parser, source);

    int status = 0;

    // Parse and execute scenarios until EOF or a parsing error.
    for (;;) {
        Scenario* scenario = NULL;

        ParseStatus parse_status =
            parser_next_scenario(&parser, &scenario);

        if (parse_status == PARSE_END) {
            break;
        }

        if (parse_status == PARSE_FAILED) {
            fprintf(stderr, "Parse error: %s\n", parser.error);
            status = EINVAL;
            break;
        }

        // A scenario was successfully parsed.
        RunnerResult result;

        err = runner_run(scenario, options, &result);

        if (err != 0) {
            fprintf(
                stderr,
                "Failed to run scenario '%s': %s\n",
                scenario->name,
                strerror(err)
            );

            if (status == 0) {
                status = err;
            }
        } else {
            printf(
                "Scenario '%s': %s (%ld ms)\n",
                scenario->name,
                runner_outcome_name(result.outcome),
                result.elapsed_ms
            );
        }

        // The runner only borrows the Scenario.
        scenario_destroy(scenario);
    }

    free(source);

    return status;
}