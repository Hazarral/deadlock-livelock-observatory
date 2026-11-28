#include "dlo/dlo_grammar.h"

typedef struct NestRule {
    TokenKind kind;
    int depth;
} NestRule;

static constexpr NestRule nesting_rules[] = {
    { TOKEN_SCENARIO, 0 },
    { TOKEN_RESOURCE, 1 },
    { TOKEN_THREAD, 1 },
    { TOKEN_EXECUTE, 1 },
};

static constexpr size_t nesting_rules_length = sizeof(nesting_rules) / sizeof(nesting_rules[0]);

static int depth_of(TokenKind kind) {
    for (size_t i = 0; i < nesting_rules_length; i++) {
        if (nesting_rules[i].kind == kind)
            return nesting_rules[i].depth;
    }
    return -1;  // not a nesting keyword
}

bool grammar_allows(TokenKind parent, TokenKind child) {
    int parent_depth = depth_of(parent);
    int child_depth = depth_of(child);
    if (parent_depth < 0 || child_depth < 0) return false;
    return child_depth == parent_depth + 1;   // direct child only
}

static const TokenKind string_keywords[] = {
    TOKEN_SCENARIO,
    TOKEN_POLICY,
};

static constexpr size_t string_keywords_length = sizeof(string_keywords) / sizeof(string_keywords[0]);

bool grammar_takes_string(TokenKind kind) {
    for (size_t i = 0; i < string_keywords_length; i++) {
        if (string_keywords[i] == kind)
            return true;
    }
    return false;
}