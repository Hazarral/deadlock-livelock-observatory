#ifndef DLO_VOCAB_H
#define DLO_VOCAB_H

#include <stddef.h>

/*
 * dlo_vocab.h
 * Deadlock-Livelock Observatory
 * The Domain Specific Language (DSL) for describing deadlock and livelock scenarios
 * File extension: .dlo
 */

typedef enum TokenKind {
    //keywords
    TOKEN_SCENARIO,
    TOKEN_RESOURCE,
    TOKEN_THREAD,
    TOKEN_POLICY,
    TOKEN_EXECUTE,
    TOKEN_ACQUIRE,
    TOKEN_RELEASE,
    TOKEN_WORK,
    TOKEN_WAIT,

    //identifiers
    TOKEN_IDENTIFIER,

    //symbols
    TOKEN_LBRACE, // {
    TOKEN_RBRACE, // }
    TOKEN_SEMICOLON, // ;
    TOKEN_QUOTE, // "
    TOKEN_COMMENT, // Literally // like C

    //literals
    TOKEN_STRING, //The entire "string literal" will include the quotes, and will be classified as a single token
    TOKEN_INTEGER, //A sequence of digits, classified as a single token. Decimals are not supported

    //EOF and errors
    TOKEN_EOF,
    TOKEN_ERROR //Unexpected or invalid tokens
} TokenKind;

//Actual token we will use in the parser, contains the kind of token, 
//the start of the token in the source code, and the length of the token
typedef struct Token {
    TokenKind kind;
    const char* start;
    size_t length;
    int line;
    int column;
} Token;

//Take a string from the original input, determine exactly what kind of token it is, 
//and return the corresponding TokenKind. This only works on words, not special characters or string literals
TokenKind classify(const char *start, size_t length); //Remove static, we do actually need this for dlo_lexer.c

// Returns the symbol's kind, or TOKEN_ERROR if the character isn't a recognized symbol
TokenKind classify_symbol(char c); //Remove static, we do actually need this for dlo_lexer.c

#endif // DLO_VOCAB_H