#include "dlo/dlo_scenario.h"
#include "constants.h"

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static constexpr size_t initial_capacity = 4;

//Doubles an array that is full and returns the new buffer
//Returns NULL on failure, then the old buffer and the capacity are untouched
static void* grow(void* array, size_t* capacity, size_t element_size) {
    //Guard against overflow when doubling
    if (*capacity > SIZE_MAX / 2 / element_size) {
        return NULL;
    }

    size_t new_capacity = (*capacity == 0) ? initial_capacity : *capacity * 2;
    void* new_array = realloc(array, new_capacity * element_size);

    if (new_array != NULL) {
        *capacity = new_capacity;
    }
    return new_array;
}

//Makes a null-terminated copy of a piece of text
static char* copy_text(const char* start, size_t length) {
    if (length == SIZE_MAX) {
        return NULL;
    }

    char* copy = malloc(length + 1);
    if (copy == NULL) {
        return NULL;
    }

    memcpy(copy, start, length);
    copy[length] = '\0';
    return copy;
}

static int find_name(char* const* names, size_t count, const char* start, size_t length) {
    for (size_t i = 0; i < count; i++) {
        if (strlen(names[i]) == length && memcmp(names[i], start, length) == 0) {
            return (int)i;
        }
    }
    return -1;
}

//Appends a copy of the text to one of the name lists
static int add_name(char*** names, size_t* count, size_t* capacity, const char* start, size_t length) {
    if (length == 0) {
        return EINVAL;
    }
    if (find_name(*names, *count, start, length) >= 0) {
        return EEXIST;
    }
    //ids are ints
    if (*count >= INT_MAX) {
        return ENOSPC;
    }

    if (*count == *capacity) {
        char** new_names = grow(*names, capacity, sizeof(char*));
        if (new_names == NULL) {
            return ENOMEM;
        }
        *names = new_names;
    }

    char* copy = copy_text(start, length);
    if (copy == NULL) {
        return ENOMEM;
    }

    (*names)[*count] = copy;
    (*count)++;
    return 0;
}

//Replaces the string in `field` by a copy of the text
static int set_text(char** field, const char* start, size_t length) {
    char* copy = copy_text(start, length);
    if (copy == NULL) {
        //the old value stays
        return ENOMEM;
    }

    free(*field);
    *field = copy;
    return 0;
}

Scenario* scenario_create(void) {
    //calloc leaves every pointer NULL and every count 0, the arrays are allocated on first use
    return calloc(1, sizeof(Scenario));
}

int scenario_destroy(Scenario* scenario) {
    if (scenario == NULL) {
        return EINVAL;
    }

    for (size_t i = 0; i < scenario->resource_count; i++) {
        free(scenario->resources[i]);
    }
    for (size_t i = 0; i < scenario->thread_count; i++) {
        free(scenario->threads[i]);
    }

    free(scenario->resources);
    free(scenario->threads);
    free(scenario->instructions);
    free(scenario->name);
    free(scenario->policy);
    free(scenario);
    return 0;
}

int scenario_set_name(Scenario* scenario, const char* start, size_t length) {
    if (scenario == NULL || start == NULL) {
        return EINVAL;
    }
    return set_text(&scenario->name, start, length);
}

int scenario_set_policy(Scenario* scenario, const char* start, size_t length) {
    if (scenario == NULL || start == NULL) {
        return EINVAL;
    }
    return set_text(&scenario->policy, start, length);
}

int scenario_add_resource(Scenario* scenario, const char* start, size_t length) {
    if (scenario == NULL || start == NULL) {
        return EINVAL;
    }
    return add_name(&scenario->resources, &scenario->resource_count,
                    &scenario->resource_capacity, start, length);
}

int scenario_add_thread(Scenario* scenario, const char* start, size_t length) {
    if (scenario == NULL || start == NULL) {
        return EINVAL;
    }
    //A duplicate is reported as such, even when the list is full
    if (scenario->thread_count >= MAX_THREADS && scenario_find_thread(scenario, start, length) < 0) {
        return ENOSPC;
    }
    return add_name(&scenario->threads, &scenario->thread_count,
                    &scenario->thread_capacity, start, length);
}

int scenario_find_resource(const Scenario* scenario, const char* start, size_t length) {
    if (scenario == NULL || start == NULL) {
        return -1;
    }
    return find_name(scenario->resources, scenario->resource_count, start, length);
}

int scenario_find_thread(const Scenario* scenario, const char* start, size_t length) {
    if (scenario == NULL || start == NULL) {
        return -1;
    }
    return find_name(scenario->threads, scenario->thread_count, start, length);
}

int scenario_add_instruction(Scenario* scenario, Instruction instruction) {
    if (scenario == NULL) {
        return EINVAL;
    }

    if (instruction.thread_id < 0 || (size_t)instruction.thread_id >= scenario->thread_count) {
        return EINVAL;
    }

    switch (instruction.type) {
        case INSTRUCTION_ACQUIRE:
        case INSTRUCTION_RELEASE:
            if (instruction.resource_id < 0
                || (size_t)instruction.resource_id >= scenario->resource_count
                || instruction.duration != 0) {
                return EINVAL;
            }
            break;

        case INSTRUCTION_WORK:
        case INSTRUCTION_WAIT:
            if (instruction.resource_id != -1 || instruction.duration < 0) {
                return EINVAL;
            }
            break;

        default:
            return EINVAL;
    }

    if (scenario->instruction_count == scenario->instruction_capacity) {
        Instruction* new_instructions = grow(scenario->instructions,
                                             &scenario->instruction_capacity,
                                             sizeof(Instruction));
        if (new_instructions == NULL) {
            return ENOMEM;
        }
        scenario->instructions = new_instructions;
    }

    scenario->instructions[scenario->instruction_count] = instruction;
    scenario->instruction_count++;
    return 0;
}
