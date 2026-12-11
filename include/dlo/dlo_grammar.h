#ifndef DLO_GRAMMAR_H
#define DLO_GRAMMAR_H

#include <stdbool.h>

#include "dlo_vocab.h"

//Returns true if `child` may appear directly inside `parent`.
bool grammar_allows(TokenKind parent, TokenKind child);

//Does this token accept a string literal as its next token? Only scenario and policy do.
bool grammar_takes_string(TokenKind kind);

/*
 * Production rules of the .dlo language, enforced by dlo_parser.c
 * "x" literal text, UPPERCASE token type, | or, { x } zero or more
 *
 * file             = scenario { scenario } EOF
 * scenario         = "scenario" STRING "{" { section } "}"
 * section          = resource_section | thread_section
 *                  | execute_section  | policy_statement
 *
 * resource_section = "resource" "{" declaration { declaration } "}"
 * thread_section   = "thread"   "{" declaration { declaration } "}"
 * execute_section  = "execute"  "{" { instruction } "}"
 * policy_statement = "policy" STRING ";"
 *
 * declaration      = IDENTIFIER ";"
 * instruction      = IDENTIFIER operation ";"
 * operation        = ( "acquire" | "release" ) IDENTIFIER
 *                  | ( "work" | "wait" ) INTEGER
 *
 * Checked by the parser, not expressed above:
 * each scenario has exactly one resource, thread, execute and policy section (a scenario can't be a scenario without any of these)
 * names are unique and declared before use
 * at most MAX_THREADS threads
 */

#endif // DLO_GRAMMAR_H