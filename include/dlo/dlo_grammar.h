#ifndef DLO_GRAMMAR_H
#define DLO_GRAMMAR_H

#include <stdbool.h>

#include "dlo_vocab.h"

//Find depth of this token in the grammar, -1 if not found
static int depth_of(TokenKind kind);

//Returns true if `child` may appear directly inside `parent`.
bool grammar_allows(TokenKind parent, TokenKind child);

//Doe sthis token accept a string literal as its next token? Only scenario and policy do.
bool grammar_takes_string(TokenKind kind);

//TODO: add production rules to identify which is allowed before and after what token, 
//and which tokens can be nested inside which other tokens. This will be used to validate the syntax of the DSL files.
//For every statement inside execute block, it is a group of 4 tokens: <identifier> <operator> <identifier | integer> <semicolon>.
#endif // DLO_GRAMMAR_H