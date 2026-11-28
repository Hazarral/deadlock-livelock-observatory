#include "dlo/dlo_lexer.h"
#include "dlo/dlo_vocab.h"
#include <ctype.h>

void lexer_init(Lexer* lexer, const char* source) {
    lexer->current = source;
    lexer->line = 1;
    lexer->column = 1;
}

//Consume one character and keep the source location up to date
static void advance(Lexer* lexer) {
    if (*lexer->current == '\n') {
        lexer->line++;
        lexer->column = 1;
    } else {
        lexer->column++;
    }
    lexer->current++;
}

static void skip_whitespace_and_comments(Lexer* lexer) {
    for (;;) {
        if (isspace((unsigned char)*lexer->current)) {
            advance(lexer);
        } else if (lexer->current[0] == '/' && lexer->current[1] == '/') {
            while (*lexer->current != '\0' && *lexer->current != '\n') {
                advance(lexer);
            }
        } else {
            return;
        }
    }
}

static bool is_word_char(char c) {
    return isalnum((unsigned char)c) || c == '_';
}

//Consumes a run of letters, digits and underscores
static void read_word(Lexer* lexer) {
    while (is_word_char(*lexer->current)) {
        advance(lexer);
    }
}

static TokenKind read_integer(Lexer* lexer) {
    while (isdigit((unsigned char)*lexer->current)) {
        advance(lexer);
    }
    //"100ms" is one bad token, not an integer followed by an identifier
    if (is_word_char(*lexer->current)) {
        read_word(lexer);
        return TOKEN_ERROR;
    }
    return TOKEN_INTEGER;
}

//A string must close on the line it opens
static TokenKind read_string(Lexer* lexer) {
    advance(lexer); //opening quote
    while (*lexer->current != '\0' && *lexer->current != '\n' && *lexer->current != '"') {
        advance(lexer);
    }
    if (*lexer->current != '"') {
        return TOKEN_ERROR;
    }
    advance(lexer); //closing quote
    return TOKEN_STRING;
}

Token lexer_next_token(Lexer* lexer) {
    skip_whitespace_and_comments(lexer);

    Token token = {
        .kind = TOKEN_EOF,
        .start = lexer->current,
        .length = 0,
        .line = lexer->line,
        .column = lexer->column
    };

    char c = *lexer->current;
    if (c == '\0') {
        return token;
    }

    if (isdigit((unsigned char)c)) {
        token.kind = read_integer(lexer);
    } else if (is_word_char(c)) {
        read_word(lexer);
        token.kind = classify(token.start, (size_t)(lexer->current - token.start));
    } else if (c == '"') {
        token.kind = read_string(lexer);
    } else {
        advance(lexer);
        token.kind = classify_symbol(c);
    }

    token.length = (size_t)(lexer->current - token.start);
    return token;
}