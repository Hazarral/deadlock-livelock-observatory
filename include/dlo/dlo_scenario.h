#ifndef DLO_SCENARIO_H
#define DLO_SCENARIO_H

#include <stddef.h>

/*
 * A Scenario is the in-memory form of a .dlo file
 * The parser builds it from the lexer's tokens, the runner reads it and executes it
 * The Scenario itself only stores data, it runs nothing
*/

//What a single step of the execute block does
typedef enum InstructionType {
    INSTRUCTION_ACQUIRE,
    INSTRUCTION_RELEASE,
    INSTRUCTION_WORK,
    INSTRUCTION_WAIT
} InstructionType;

//One step, for example "T1 acquire R1;"
typedef struct Instruction {
    InstructionType type;
    int thread_id;   //index into Scenario::threads
    int resource_id; //index into Scenario::resources, -1 for work and wait
    int duration;    //for work and wait, 0 for acquire and release
    int line;        //line in the .dlo file, for error messages
} Instruction;

//The whole parsed file
//Every array has a count (used) and a capacity (allocated), so it can grow when full
typedef struct Scenario {
    char* name;   //null-terminated, without the quotes
    char* policy; //null-terminated, without the quotes, NULL if the file sets none

    char** resources; //declared names, the position in the array is the resource id
    size_t resource_count;
    size_t resource_capacity;

    char** threads; //declared names, the position in the array is the thread id
    size_t thread_count;
    size_t thread_capacity;

    Instruction* instructions; //in the order they appear in the file
    size_t instruction_count;
    size_t instruction_capacity;
} Scenario;

#endif //DLO_SCENARIO_H
