#include "loader.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "obs_log.h"
#include "dlo/dlo_parser.h"
#include "dlo/dlo_scenario.h"
#include "dlo/dlo_runner.h"

//Direct string literal concatenation
#define LOG_PATH DLO_LOG_DIR "/observatory.jsonl"
#define INPUT_SIZE 4096
#define MAIN_COMPONENT "MAIN"

static char* read_file(FILE* file) {
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return NULL;
    }

    long size = ftell(file);
    if (size < 0) {
        fclose(file);
        return NULL;
    }

    rewind(file);

    char* content = malloc((size_t)size + 1);
    if (content == NULL) {
        fclose(file);
        return NULL;
    }

    size_t bytes_read = fread(content, 1, (size_t)size, file);
    fclose(file);

    if (bytes_read != (size_t)size) {
        free(content);
        return NULL;
    }

    content[bytes_read] = '\0';

    return content;
}

void run_deadlock_livelock_observatory(void) {
    if (obs_log_init(LOG_PATH, true) != 0) {
        fprintf(stderr, "Could not open %s\n", LOG_PATH);
    }

    obs_log_message(MAIN_COMPONENT, "Welcome to Deadlock-Livelock Observatory :3\n");

    //I/O loop with manual file path 
    char filepath[INPUT_SIZE];
    while (true) {
        //1. Filepath handling
        //Immediate prompt
        obs_log_message(MAIN_COMPONENT, "Enter the .dlo file path (or 'q' to exit): ");
        fflush(stdout);

        if (fgets(filepath, sizeof(filepath), stdin) == NULL) {
            obs_log_message(MAIN_COMPONENT, "Error: fgets returns NULL\n");
        }

        //Remove trailing newline, use automatic find + length indexing here
        filepath[strcspn(filepath, "\r\n")] = '\0';

        if (strcmp(filepath, "q") == 0) {
            obs_log_message(MAIN_COMPONENT, "Goodbye user =w=\n");
            break;
        }

        //Nothing found, can be a mistake
        if (filepath[0] == '\0') {
            continue;
        }

        //2. File handling
        FILE* input = fopen(filepath, "r");
        
        //Not too catastrophic, move to next iteration
        if (input == NULL) {
            obs_log_message(MAIN_COMPONENT, "Error: Cannot open %s\n", filepath);
            continue;
        }

        char* content = read_file(input);
        if (content == NULL) {
            obs_log_message(MAIN_COMPONENT, "Error: cannot read file content as string\n");
            continue;
        }

        //3. Parser + Scenario
        Parser parser;
        parser_init(&parser, content);

        //Scenario is very weird here, but basically it has to accept a pointer to a scenario pointer
        Scenario* scenario = NULL;
        ParseStatus status = parser_next_scenario(&parser, &scenario);

        if (status == PARSE_FAILED) {
            obs_log_message(MAIN_COMPONENT, "Error: parse failed\n");
            break;
        }

        if (status == PARSE_END) {
            continue;
        }

        //PARSE_SUCCESS here
        //Use default options (NULL) and store result (runner_run will allocate)
        RunnerResult result;
        int err = runner_run(scenario, NULL, &result);

        if (err != 0) {
            obs_log_message(MAIN_COMPONENT, "Error: runner failed with error %d\n", err);
            break;
        }

        const char* outcome = runner_outcome_name(result.outcome);
        obs_log_message(MAIN_COMPONENT, "Completed result: %s\n", outcome);
    }

    obs_log_close();
}