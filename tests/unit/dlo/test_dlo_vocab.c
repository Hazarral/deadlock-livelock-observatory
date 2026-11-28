#include <assert.h>
#include <stdio.h>

#include "dlo/dlo_vocab.h"

static void test_all_keywords(void) {
    assert(classify("scenario", 8) == TOKEN_SCENARIO);
    assert(classify("resource", 8) == TOKEN_RESOURCE);
    assert(classify("thread", 6) == TOKEN_THREAD);
    assert(classify("policy", 6) == TOKEN_POLICY);
    assert(classify("execute", 7) == TOKEN_EXECUTE);
    assert(classify("acquire", 7) == TOKEN_ACQUIRE);
    assert(classify("release", 7) == TOKEN_RELEASE);
    assert(classify("work", 4) == TOKEN_WORK);
    assert(classify("wait", 4) == TOKEN_WAIT);

    printf("[PASS] all_keywords\n");
}

static void test_unknown_words(void) {
    assert(classify("foobar", 6) == TOKEN_IDENTIFIER);
    assert(classify("hello", 5) == TOKEN_IDENTIFIER);
    assert(classify("scenariox", 9) == TOKEN_IDENTIFIER);

    printf("[PASS] unknown_words\n");
}

static void test_keyword_length(void) {
    assert(classify("scenario", 7) == TOKEN_IDENTIFIER);
    assert(classify("thread", 5) == TOKEN_IDENTIFIER);
    assert(classify("work", 3) == TOKEN_IDENTIFIER);

    printf("[PASS] keyword_length\n");
}

static void test_case_sensitivity(void) {
    assert(classify("Scenario", 8) == TOKEN_IDENTIFIER);
    assert(classify("SCENARIO", 8) == TOKEN_IDENTIFIER);
    assert(classify("Thread", 6) == TOKEN_IDENTIFIER);
    assert(classify("WORK", 4) == TOKEN_IDENTIFIER);

    printf("[PASS] case_sensitivity\n");
}

static void test_all_symbols(void) {
    assert(classify_symbol('{') == TOKEN_LBRACE);
    assert(classify_symbol('}') == TOKEN_RBRACE);
    assert(classify_symbol(';') == TOKEN_SEMICOLON);
    assert(classify_symbol('"') == TOKEN_QUOTE);

    printf("[PASS] all_symbols\n");
}

static void test_unknown_symbols(void) {
    assert(classify_symbol('(') == TOKEN_ERROR);
    assert(classify_symbol(')') == TOKEN_ERROR);
    assert(classify_symbol('[') == TOKEN_ERROR);
    assert(classify_symbol('@') == TOKEN_ERROR);
    assert(classify_symbol('\0') == TOKEN_ERROR);
    assert(classify_symbol('?') == TOKEN_ERROR);

    printf("[PASS] unknown_symbols\n");
}

static void test_non_null_terminated_input(void) {
    const char source[] = "scenarioXYZ";

    assert(classify(source, 8) == TOKEN_SCENARIO);
    assert(classify(source + 8, 3) == TOKEN_IDENTIFIER);

    printf("[PASS] non_null_terminated_input\n");
}

int main(void) {
    test_all_keywords();
    test_unknown_words();
    test_keyword_length();
    test_case_sensitivity();
    test_all_symbols();
    test_unknown_symbols();
    test_non_null_terminated_input();

    printf("=========================\n");
    printf("All vocabulary tests passed!\n");

    return 0;
}
