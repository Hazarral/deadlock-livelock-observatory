#ifndef DLO_PARSER_H
#define DLO_PARSER_H

#include "dlo_lexer.h"
#include "dlo_scenario.h"

//test

#define DLO_ERROR_SIZE (256)

typedef enum ParseStatus {
    PARSE_PASS, //a scenario was parsed successfully
    PARSE_END, //there is no scenario left to parse
    PARSE_FAILED //the parse failed, parser -> error
} ParseStatus;

typedef struct Parser {
    Lexer lexer;
    Token current;
    int scenarios_parsed;
    bool failed;
    char error[DLO_ERROR_SIZE]; //error with line, column
} Parser;

void parser_init(Parser* parser, const char* source);
//on PARSE_PASS, *scenario is a new Scenario that the caller releases with scenario_destroy
//otherwise *scenario is NULL. Parsing stops at the first error
ParseStatus parser_next_scenario(Parser* parser, Scenario** scenario);
#endif //DLO_PARSER_H