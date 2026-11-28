#ifndef DLO_SCENARIO_H
#define DLO_SCENARIO_H

/*
 * TO DO: add InstructionType, Instruction & Scenario
 * Basically, we need to know what are the instructions (as parsed from token received from lexer) to build a scenario,
 * then is scenario is built for runner to read, this runner will then be called by main to actually call the functions
 * and begin to work as what we've declared in the .dlo file
*/

/*
 * InstructionType -> acquire, release, work, wait
 * Instruction -> thread_id, resource_id, duration, line
 * Scenario -> store the parsed scenario
*/
#endif //DLO_SCENARIO_H
