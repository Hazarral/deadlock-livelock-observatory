#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "dlo/dlo_parser.h"

#define DECLARE "scenario \"x\" { resource { R1; } thread { T1; } "

static void test_valid_file(void) {
    Parser parser;
    Scenario* s;
    parser_init(&parser,
        "// demo\n"
        "scenario \"Deadlock Test\" {\n"
        "    resource { R1; R2; }\n"
        "    thread { T1; T2; }\n"
        "    execute {\n"
        "        T1 acquire R1;\n"
        "        T2 acquire R2;\n"
        "        T2 work 100;\n"
        "        T1 wait 5;\n"
        "        T1 release R1;\n"
        "    }\n"
        "    policy \"blocking\";\n"
        "}\n"
        "scenario \"Second\" { policy \"p\"; thread { T9; } resource { R9; } execute { } }\n");

    ParseStatus status = parser_next_scenario(&parser, &s);
    assert(status == PARSE_PASS);
    assert(strcmp(s->name, "Deadlock Test") == 0);
    assert(strcmp(s->policy, "blocking") == 0);
    assert(s->resource_count == 2 && strcmp(s->resources[1], "R2") == 0);
    assert(s->thread_count == 2 && strcmp(s->threads[1], "T2") == 0);
    assert(s->instruction_count == 5);
    assert(s->instructions[1].thread_id == 1 && s->instructions[1].resource_id == 1);
    assert(s->instructions[2].type == INSTRUCTION_WORK && s->instructions[2].duration == 100);
    assert(s->instructions[2].line == 8 && s->instructions[2].resource_id == -1);
    assert(s->instructions[4].type == INSTRUCTION_RELEASE);
    scenario_destroy(s);

    status = parser_next_scenario(&parser, &s);
    assert(status == PARSE_PASS);
    assert(strcmp(s->name, "Second") == 0 && s->instruction_count == 0);
    scenario_destroy(s);

    status = parser_next_scenario(&parser, &s);
    assert(status == PARSE_END && s == NULL);
}

static void expect_error(const char* source, const char* message) {
    Parser parser;
    Scenario* s;
    parser_init(&parser, source);

    ParseStatus status = parser_next_scenario(&parser, &s);
    if (status != PARSE_FAILED || strstr(parser.error, message) == NULL) {
        fprintf(stderr, "source: %s\nwanted: %s\ngot:    %s\n", source, message, parser.error);
    }
    assert(status == PARSE_FAILED && s == NULL);
    assert(strstr(parser.error, message) != NULL);

    status = parser_next_scenario(&parser, &s);
    assert(status == PARSE_FAILED);
}

static void test_too_many_threads(void) {
    char source[2048] = "scenario \"x\" { thread { ";
    for (int i = 0; i <= 64; i++) {
        char name[16];
        snprintf(name, sizeof(name), "T%d; ", i);
        strcat(source, name);
    }
    expect_error(source, "too many threads, the limit is 64");
}

int main(void) {
    test_valid_file();
    printf("PASS Valid file\n");
    test_too_many_threads();
    printf("PASS Too many threads\n");
    expect_error("", "the file has no scenario");
    printf("PASS Empty scenario\n");
    expect_error("scenario x", "expected a scenario name in quotes but found 'x'");
    printf("PASS Invalid scenario\n");
    expect_error(DECLARE "execute {\n T1 acquire R1\n T1 release R1; } }",
                 "line 3, column 2: expected ';' but found 'T1'");
    printf("PASS Missing semi-colon\n");
    expect_error("scenario \"x\" { resource { } }", "expected a name but found '}'");
    printf("PASS No resource name\n");
    expect_error("scenario \"x\" { resource { R1; R1; } }", "duplicate resource 'R1'");
    printf("PASS Duplicate resources\n");
    expect_error(DECLARE "thread { T2; } }", "duplicate 'thread' section");
    printf("PASS Duplicate thread\n");
    expect_error(DECLARE "execute { } }", "scenario is missing 'policy'");
    printf("PASS Missing policy\n");
    expect_error(DECLARE "execute { T2 work 1; } }", "unknown thread 'T2'");
    printf("PASS Unknown thread\n");
    expect_error(DECLARE "execute { T1 acquire R2; } }", "unknown resource 'R2'");
    printf("PASS Unknown resource\n");
    expect_error(DECLARE "execute { T1 sleep 1; } }", "expected 'acquire'");
    printf("PASS Unknown operation\n");
    expect_error(DECLARE "execute { T1 work 99999999999999999999; } }", "is too large");
    printf("PASS Number too large\n");
    expect_error(DECLARE "execute { T1 work 1;", "reached end of file");
    printf("PASS Unclosed block\n");
    printf("=========================\n");
    printf("All parser tests passed\n");
    return 0;
}
