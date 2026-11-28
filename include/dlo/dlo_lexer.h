#ifndef DLO_LEXER_H
#define DLO_LEXER_H

#include "dlo_vocab.h"

typedef struct Lexer {
    const char* current; //next unread character (the source must be NULL free)
    int line;
    int column;
} Lexer;

void lexer_init(Lexer* lexer, const char* source);

//reads next token, TOKEN_EOF (end-of-file) forever once the source is used up
Token lexer_next_token(Lexer* lexer);
#endif //DLO_LEXER_H
