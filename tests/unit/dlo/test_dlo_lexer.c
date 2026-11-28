#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "dlo/dlo_lexer.h"

//Reads one token and checks everything about it
static void expect(Lexer* lexer, TokenKind kind, const char* text, int line, int column) {
    Token token = lexer_next_token(lexer);

    bool ok = token.kind == kind
        && token.length == strlen(text)
        && memcmp(token.start, text, token.length) == 0
        && token.line == line
        && token.column == column;

    if (!ok) {
        fprintf(stderr, "expected kind %d '%s' at %d:%d, got kind %d '%.*s' at %d:%d\n",
                (int)kind, text, line, column,
                (int)token.kind, (int)token.length, token.start, token.line, token.column);
    }
    assert(ok);
}

static void test_empty_source(void) {
    Lexer lexer;
    lexer_init(&lexer, "");
    expect(&lexer, TOKEN_EOF, "", 1, 1);
    //EOF must repeat, the parser may ask again
    expect(&lexer, TOKEN_EOF, "", 1, 1);
}

static void test_keywords(void) {
    Lexer lexer;
    lexer_init(&lexer, "scenario resource thread policy execute acquire release work wait");
    expect(&lexer, TOKEN_SCENARIO, "scenario", 1, 1);
    expect(&lexer, TOKEN_RESOURCE, "resource", 1, 10);
    expect(&lexer, TOKEN_THREAD, "thread", 1, 19);
    expect(&lexer, TOKEN_POLICY, "policy", 1, 26);
    expect(&lexer, TOKEN_EXECUTE, "execute", 1, 33);
    expect(&lexer, TOKEN_ACQUIRE, "acquire", 1, 41);
    expect(&lexer, TOKEN_RELEASE, "release", 1, 49);
    expect(&lexer, TOKEN_WORK, "work", 1, 57);
    expect(&lexer, TOKEN_WAIT, "wait", 1, 62);
    expect(&lexer, TOKEN_EOF, "", 1, 66);
}

//Words that only look like keywords
static void test_identifiers(void) {
    Lexer lexer;
    lexer_init(&lexer, "R1 _tmp Scenario works wor");
    expect(&lexer, TOKEN_IDENTIFIER, "R1", 1, 1);
    expect(&lexer, TOKEN_IDENTIFIER, "_tmp", 1, 4);
    expect(&lexer, TOKEN_IDENTIFIER, "Scenario", 1, 9);
    expect(&lexer, TOKEN_IDENTIFIER, "works", 1, 18);
    expect(&lexer, TOKEN_IDENTIFIER, "wor", 1, 24);
    expect(&lexer, TOKEN_EOF, "", 1, 27);
}

static void test_scenario(void) {
    Lexer lexer;
    lexer_init(&lexer,
        "scenario \"Deadlock Test\" {\n"
        "    execute {\n"
        "        T1 acquire R1;\n"
        "        T1 work 100;\n"
        "    }\n"
        "}");
    expect(&lexer, TOKEN_SCENARIO, "scenario", 1, 1);
    expect(&lexer, TOKEN_STRING, "\"Deadlock Test\"", 1, 10);
    expect(&lexer, TOKEN_LBRACE, "{", 1, 26);
    expect(&lexer, TOKEN_EXECUTE, "execute", 2, 5);
    expect(&lexer, TOKEN_LBRACE, "{", 2, 13);
    expect(&lexer, TOKEN_IDENTIFIER, "T1", 3, 9);
    expect(&lexer, TOKEN_ACQUIRE, "acquire", 3, 12);
    expect(&lexer, TOKEN_IDENTIFIER, "R1", 3, 20);
    expect(&lexer, TOKEN_SEMICOLON, ";", 3, 22);
    expect(&lexer, TOKEN_IDENTIFIER, "T1", 4, 9);
    expect(&lexer, TOKEN_WORK, "work", 4, 12);
    expect(&lexer, TOKEN_INTEGER, "100", 4, 17);
    expect(&lexer, TOKEN_SEMICOLON, ";", 4, 20);
    expect(&lexer, TOKEN_RBRACE, "}", 5, 5);
    expect(&lexer, TOKEN_RBRACE, "}", 6, 1);
    expect(&lexer, TOKEN_EOF, "", 6, 2);
}

static void test_comments_and_whitespace(void) {
    Lexer lexer;
    //Windows line endings, tabs, and a comment on the last line with no newline
    lexer_init(&lexer, "// first\r\n\tR1;// second\r\n\r\n// last");
    expect(&lexer, TOKEN_IDENTIFIER, "R1", 2, 2);
    expect(&lexer, TOKEN_SEMICOLON, ";", 2, 4);
    expect(&lexer, TOKEN_EOF, "", 4, 8);
}

//Comment markers inside a string are part of the string
static void test_strings(void) {
    Lexer lexer;
    lexer_init(&lexer, "\"\" \"a // b\"");
    expect(&lexer, TOKEN_STRING, "\"\"", 1, 1);
    expect(&lexer, TOKEN_STRING, "\"a // b\"", 1, 4);
    expect(&lexer, TOKEN_EOF, "", 1, 12);
}

static void test_errors(void) {
    Lexer lexer;
    lexer_init(&lexer, "100ms @ / -5\n\"open\nR1 \"end");
    expect(&lexer, TOKEN_ERROR, "100ms", 1, 1);
    expect(&lexer, TOKEN_ERROR, "@", 1, 7);
    expect(&lexer, TOKEN_ERROR, "/", 1, 9);
    expect(&lexer, TOKEN_ERROR, "-", 1, 11); //negative numbers are not supported
    expect(&lexer, TOKEN_INTEGER, "5", 1, 12);
    expect(&lexer, TOKEN_ERROR, "\"open", 2, 1); //unterminated at end of line
    expect(&lexer, TOKEN_IDENTIFIER, "R1", 3, 1); //lexing continues afterwards
    expect(&lexer, TOKEN_ERROR, "\"end", 3, 4); //unterminated at end of file
    expect(&lexer, TOKEN_EOF, "", 3, 8);
}

int main(void) {
    test_empty_source();
    printf("PASS test_empty_source\n");
    test_keywords();
    printf("PASS test_keywords\n");
    test_identifiers();
    printf("PASS test_identifiers\n");
    test_scenario();
    printf("PASS test_scenario\n");
    test_comments_and_whitespace();
    printf("PASS test_comments_and_whitespace\n");
    test_strings();
    printf("PASS test_strings\n");
    test_errors();

    printf("=========================\n");
    printf("All lexer tests passed!\n");
    return 0;
}