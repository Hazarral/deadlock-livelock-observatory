#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "constants.h"
#include "dlo/dlo_scenario.h"

//Shorthands for passing a whole string literal as (start, length)
static int add_resource(Scenario* scenario, const char* name) {
    return scenario_add_resource(scenario, name, strlen(name));
}

static int add_thread(Scenario* scenario, const char* name) {
    return scenario_add_thread(scenario, name, strlen(name));
}

static void test_create_destroy(void) {
    Scenario* scenario = scenario_create();

    assert(scenario != NULL);
    assert(scenario->name == NULL);
    assert(scenario->policy == NULL);
    assert(scenario->resource_count == 0);
    assert(scenario->thread_count == 0);
    assert(scenario->instruction_count == 0);
    assert(scenario_destroy(scenario) == 0);
}

static void test_name_and_policy(void) {
    Scenario* scenario = scenario_create();
    assert(scenario != NULL);

    //Only the first `length` characters are copied
    char source[] = "Deadlock Test\" {";
    assert(scenario_set_name(scenario, source, 13) == 0);
    assert(strcmp(scenario->name, "Deadlock Test") == 0);

    //The scenario owns a copy, changing the source must not affect it
    source[0] = 'X';
    assert(strcmp(scenario->name, "Deadlock Test") == 0);

    //Setting again replaces the value
    assert(scenario_set_name(scenario, "Other", 5) == 0);
    assert(strcmp(scenario->name, "Other") == 0);

    assert(scenario_set_policy(scenario, "blocking", 8) == 0);
    assert(strcmp(scenario->policy, "blocking") == 0);

    //"" is a valid string literal
    assert(scenario_set_name(scenario, "", 0) == 0);
    assert(strcmp(scenario->name, "") == 0);

    assert(scenario_destroy(scenario) == 0);
}

static void test_declarations(void) {
    Scenario* scenario = scenario_create();
    assert(scenario != NULL);

    assert(add_resource(scenario, "R1") == 0);
    assert(add_resource(scenario, "R2") == 0);
    assert(add_thread(scenario, "T1") == 0);

    //Ids are the positions of the names
    assert(scenario_find_resource(scenario, "R1", 2) == 0);
    assert(scenario_find_resource(scenario, "R2", 2) == 1);
    assert(scenario_find_thread(scenario, "T1", 2) == 0);

    //A name inside a longer source
    assert(scenario_find_resource(scenario, "R2;", 2) == 1);

    //Unknown names, prefixes, and the wrong list
    assert(scenario_find_resource(scenario, "R3", 2) == -1);
    assert(scenario_find_resource(scenario, "R", 1) == -1);
    assert(scenario_find_resource(scenario, "R10", 3) == -1);
    assert(scenario_find_thread(scenario, "R1", 2) == -1);

    assert(add_resource(scenario, "R1") == EEXIST);
    assert(add_thread(scenario, "T1") == EEXIST);
    assert(add_resource(scenario, "") == EINVAL);
    assert(scenario->resource_count == 2);
    assert(scenario->thread_count == 1);

    assert(scenario_destroy(scenario) == 0);
}

static void test_growth(void) {
    Scenario* scenario = scenario_create();
    assert(scenario != NULL);

    char name[16];
    for (int i = 0; i < 100; i++) {
        snprintf(name, sizeof(name), "R%d", i);
        assert(add_resource(scenario, name) == 0);
    }
    assert(scenario->resource_count == 100);
    assert(scenario->resource_capacity == 128); //4 -> 8 -> ... -> 128

    for (int i = 0; i < 100; i++) {
        snprintf(name, sizeof(name), "R%d", i);
        assert(scenario_find_resource(scenario, name, strlen(name)) == i);
    }

    assert(add_thread(scenario, "T1") == 0);
    for (int i = 0; i < 100; i++) {
        Instruction instruction = { INSTRUCTION_WORK, 0, -1, i, i + 1 };
        assert(scenario_add_instruction(scenario, instruction) == 0);
    }
    assert(scenario->instruction_count == 100);
    assert(scenario->instruction_capacity == 128);

    //The order is preserved
    for (int i = 0; i < 100; i++) {
        assert(scenario->instructions[i].duration == i);
        assert(scenario->instructions[i].line == i + 1);
    }

    assert(scenario_destroy(scenario) == 0);
}

static void test_thread_limit(void) {
    Scenario* scenario = scenario_create();
    assert(scenario != NULL);

    char name[16];
    for (int i = 0; i < MAX_THREADS; i++) {
        snprintf(name, sizeof(name), "T%d", i);
        assert(add_thread(scenario, name) == 0);
    }

    assert(add_thread(scenario, "extra") == ENOSPC);
    assert(add_thread(scenario, "T0") == EEXIST);
    assert(scenario->thread_count == MAX_THREADS);

    assert(scenario_destroy(scenario) == 0);
}

static void test_instructions(void) {
    Scenario* scenario = scenario_create();
    assert(scenario != NULL);
    assert(add_thread(scenario, "T1") == 0);
    assert(add_resource(scenario, "R1") == 0);

    assert(scenario_add_instruction(scenario, (Instruction){ INSTRUCTION_ACQUIRE, 0, 0, 0, 1 }) == 0);
    assert(scenario_add_instruction(scenario, (Instruction){ INSTRUCTION_WORK, 0, -1, 100, 2 }) == 0);
    assert(scenario_add_instruction(scenario, (Instruction){ INSTRUCTION_WAIT, 0, -1, 0, 3 }) == 0);
    assert(scenario_add_instruction(scenario, (Instruction){ INSTRUCTION_RELEASE, 0, 0, 0, 4 }) == 0);

    assert(scenario->instruction_count == 4);
    assert(scenario->instructions[0].type == INSTRUCTION_ACQUIRE);
    assert(scenario->instructions[1].duration == 100);
    assert(scenario->instructions[3].type == INSTRUCTION_RELEASE);

    const Instruction invalid[] = {
        { INSTRUCTION_ACQUIRE, 1, 0, 0, 5 },   //undeclared thread
        { INSTRUCTION_ACQUIRE, -1, 0, 0, 5 },  //negative thread
        { INSTRUCTION_ACQUIRE, 0, 1, 0, 5 },   //undeclared resource
        { INSTRUCTION_RELEASE, 0, -1, 0, 5 },  //missing resource
        { INSTRUCTION_ACQUIRE, 0, 0, 10, 5 },  //acquire has no duration
        { INSTRUCTION_WORK, 0, 0, 10, 5 },     //work has no resource
        { INSTRUCTION_WAIT, 0, -1, -1, 5 },    //negative duration
        { (InstructionType)99, 0, -1, 0, 5 },  //unknown type
    };

    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        assert(scenario_add_instruction(scenario, invalid[i]) == EINVAL);
    }
    assert(scenario->instruction_count == 4);

    assert(scenario_destroy(scenario) == 0);
}

static void test_null_arguments(void) {
    assert(scenario_destroy(NULL) == EINVAL);
    assert(scenario_set_name(NULL, "a", 1) == EINVAL);
    assert(scenario_set_policy(NULL, "a", 1) == EINVAL);
    assert(add_resource(NULL, "R1") == EINVAL);
    assert(add_thread(NULL, "T1") == EINVAL);
    assert(scenario_find_resource(NULL, "R1", 2) == -1);
    assert(scenario_find_thread(NULL, "T1", 2) == -1);
    assert(scenario_add_instruction(NULL, (Instruction){ INSTRUCTION_WORK, 0, -1, 0, 1 }) == EINVAL);

    Scenario* scenario = scenario_create();
    assert(scenario != NULL);
    assert(scenario_set_name(scenario, NULL, 0) == EINVAL);
    assert(scenario_set_policy(scenario, NULL, 0) == EINVAL);
    assert(scenario_add_resource(scenario, NULL, 1) == EINVAL);
    assert(scenario_add_thread(scenario, NULL, 1) == EINVAL);
    assert(scenario_find_resource(scenario, NULL, 1) == -1);
    assert(scenario_find_thread(scenario, NULL, 1) == -1);
    assert(scenario_destroy(scenario) == 0);
}

int main(void) {
    test_create_destroy();
    printf("PASS test_create_destroy\n");
    test_name_and_policy();
    printf("PASS test_name_and_policy\n");
    test_declarations();
    printf("PASS test_declarations\n");
    test_growth();
    printf("PASS test_growth\n");
    test_thread_limit();
    printf("PASS test_thread_limit\n");
    test_instructions();
    printf("PASS test_instructions\n");
    test_null_arguments();
    printf("PASS test_null_arguments\n");

    printf("All scenario tests passed!\n");
    return 0;
}
