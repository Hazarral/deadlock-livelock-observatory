#include "dlo_vocab.h"
#include <string.h>

//A keyword is a token that has a specific meaning in the DSL, and is not an identifier
typedef struct Keyword {
    const char *text;
    TokenKind   kind;
} Keyword;

//The keywords array is used to map the text of a keyword to its corresponding TokenKind
//Also the single source of truth for all the keyword literals
static constexpr Keyword keywords[] = {
    { "scenario", TOKEN_SCENARIO },
    { "resource", TOKEN_RESOURCE },
    { "thread", TOKEN_THREAD },
    { "policy", TOKEN_POLICY },
    { "execute", TOKEN_EXECUTE },
    { "acquire", TOKEN_ACQUIRE },
    { "release", TOKEN_RELEASE },
    { "work", TOKEN_WORK },
    { "wait", TOKEN_WAIT },
};

//Special symbols used in dlo files, such as braces, semicolons, and quotes. 
//These are used to structure the DSL and separate tokens. Whitespacs are ignored completely.
typedef struct Symbol {
    char ch;
    TokenKind kind;
} Symbol;

static constexpr Symbol symbols[] = {
    { '{', TOKEN_LBRACE },
    { '}', TOKEN_RBRACE },
    { ';', TOKEN_SEMICOLON },
    { '"', TOKEN_QUOTE },
};

//The size is known at compile time, so we can use sizeof to get the number of elements in the array
static constexpr size_t keywords_length = sizeof(keywords) / sizeof(keywords[0]);
static constexpr size_t symbols_length = sizeof(symbols) / sizeof(symbols[0]);

//Take a string from the original input, determine exactly what kind of token it is, 
//and return the corresponding TokenKind. This only works on words, not special characters or string literals
static TokenKind classify(const char *start, size_t length) {
    for (size_t i = 0; i < keywords_length; i++) {
        if (strlen(keywords[i].text) == length &&
            memcmp(keywords[i].text, start, length) == 0)
            return keywords[i].kind;
    }
    return TOKEN_IDENTIFIER;
}

// Returns the symbol's kind, or TOKEN_ERROR if the character isn't a recognized symbol
static TokenKind classify_symbol(char c) {
    for (size_t i = 0; i < symbols_length; i++) {
        if (symbols[i].ch == c)
            return symbols[i].kind;
    }
    return TOKEN_ERROR;
}