#include "dlo/dlo_parser.h"
#include "constants.h"

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

//Passes a token's text to a "%.*s" format
#define TOKEN_TEXT(token) (int)(token).length, (token).start

// ---- errors ----

//Records the first error, returns false so callers can write: return fail(...)
static bool fail(Parser* parser, Token at, const char* format, ...) {
    if (!parser->failed) {
        parser->failed = true;

        int used = snprintf(parser->error, sizeof(parser->error),
                            "line %d, column %d: ", at.line, at.column);

        va_list args;
        va_start(args, format);
        vsnprintf(parser->error + used, sizeof(parser->error) - (size_t)used, format, args);
        va_end(args);
    }
    return false;
}

static bool fail_expected(Parser* parser, const char* expected) {
    Token found = parser->current;
    if (found.kind == TOKEN_EOF) {
        return fail(parser, found, "expected %s but reached end of file", expected);
    }
    return fail(parser, found, "expected %s but found '%.*s'", expected, TOKEN_TEXT(found));
}

// ---- token handling ----

static void next_token(Parser* parser) {
    parser->current = lexer_next_token(&parser->lexer);
}

//Consumes the current token if it has the wanted kind, out may be NULL
static bool expect(Parser* parser, TokenKind kind, const char* expected, Token* out) {
    if (parser->current.kind != kind) {
        return fail_expected(parser, expected);
    }
    if (out != NULL) {
        *out = parser->current;
    }
    next_token(parser);
    return true;
}

//Reads a string literal and passes its text, without the quotes, to a scenario setter
static bool parse_string(Parser* parser, Scenario* scenario,
                         int (*set)(Scenario*, const char*, size_t), const char* expected) {
    Token text;
    if (!expect(parser, TOKEN_STRING, expected, &text)) {
        return false;
    }
    if (set(scenario, text.start + 1, text.length - 2) != 0) {
        return fail(parser, text, "out of memory");
    }
    return true;
}

// ---- grammar rules, one function each ----

//"{" declaration { declaration } "}"
static bool parse_declarations(Parser* parser, Scenario* scenario,
                               int (*add)(Scenario*, const char*, size_t), const char* what) {
    if (!expect(parser, TOKEN_LBRACE, "'{'", NULL)) {
        return false;
    }

    do {
        Token name;
        if (!expect(parser, TOKEN_IDENTIFIER, "a name", &name)) {
            return false;
        }

        switch (add(scenario, name.start, name.length)) {
            case 0:
                break;
            case EEXIST:
                return fail(parser, name, "duplicate %s '%.*s'", what, TOKEN_TEXT(name));
            case ENOSPC: //only threads have a limit
                return fail(parser, name, "too many %ss, the limit is %d", what, MAX_THREADS);
            default:
                return fail(parser, name, "out of memory");
        }

        if (!expect(parser, TOKEN_SEMICOLON, "';'", NULL)) {
            return false;
        }
    } while (parser->current.kind != TOKEN_RBRACE);

    next_token(parser); //'}'
    return true;
}

static bool parse_duration(Parser* parser, int* duration) {
    Token number;
    if (!expect(parser, TOKEN_INTEGER, "a number", &number)) {
        return false;
    }

    errno = 0;
    long value = strtol(number.start, NULL, 10); //stops at the first non-digit
    if (errno == ERANGE || value > INT_MAX) {
        return fail(parser, number, "number '%.*s' is too large", TOKEN_TEXT(number));
    }
    *duration = (int)value;
    return true;
}

//IDENTIFIER operation ";"
static bool parse_instruction(Parser* parser, Scenario* scenario) {
    Token thread;
    if (!expect(parser, TOKEN_IDENTIFIER, "a thread name or '}'", &thread)) {
        return false;
    }

    Instruction instruction = { .resource_id = -1, .duration = 0, .line = thread.line };
    instruction.thread_id = scenario_find_thread(scenario, thread.start, thread.length);
    if (instruction.thread_id < 0) {
        return fail(parser, thread, "unknown thread '%.*s'", TOKEN_TEXT(thread));
    }

    switch (parser->current.kind) {
        case TOKEN_ACQUIRE: instruction.type = INSTRUCTION_ACQUIRE; break;
        case TOKEN_RELEASE: instruction.type = INSTRUCTION_RELEASE; break;
        case TOKEN_WORK:    instruction.type = INSTRUCTION_WORK;    break;
        case TOKEN_WAIT:    instruction.type = INSTRUCTION_WAIT;    break;
        default:
            return fail_expected(parser, "'acquire', 'release', 'work' or 'wait'");
    }
    next_token(parser);

    if (instruction.type == INSTRUCTION_ACQUIRE || instruction.type == INSTRUCTION_RELEASE) {
        Token resource;
        if (!expect(parser, TOKEN_IDENTIFIER, "a resource name", &resource)) {
            return false;
        }
        instruction.resource_id = scenario_find_resource(scenario, resource.start, resource.length);
        if (instruction.resource_id < 0) {
            return fail(parser, resource, "unknown resource '%.*s'", TOKEN_TEXT(resource));
        }
    } else if (!parse_duration(parser, &instruction.duration)) {
        return false;
    }

    if (!expect(parser, TOKEN_SEMICOLON, "';'", NULL)) {
        return false;
    }

    //The ids and duration were checked above, so only memory can run out here
    if (scenario_add_instruction(scenario, instruction) != 0) {
        return fail(parser, thread, "out of memory");
    }
    return true;
}

//"{" { instruction } "}"
static bool parse_execute(Parser* parser, Scenario* scenario) {
    if (!expect(parser, TOKEN_LBRACE, "'{'", NULL)) {
        return false;
    }
    while (parser->current.kind != TOKEN_RBRACE) {
        if (!parse_instruction(parser, scenario)) {
            return false;
        }
    }
    next_token(parser); //'}'
    return true;
}

//STRING ";"   whether the policy exists is checked by the runner
static bool parse_policy(Parser* parser, Scenario* scenario) {
    return parse_string(parser, scenario, scenario_set_policy, "a policy name in quotes")
        && expect(parser, TOKEN_SEMICOLON, "';'", NULL);
}

//"scenario" STRING "{" { section } "}"
static bool parse_scenario(Parser* parser, Scenario* scenario) {
    if (!expect(parser, TOKEN_SCENARIO, "'scenario'", NULL)
        || !parse_string(parser, scenario, scenario_set_name, "a scenario name in quotes")
        || !expect(parser, TOKEN_LBRACE, "'{'", NULL)) {
        return false;
    }

    bool has_resource = false;
    bool has_thread = false;
    bool has_execute = false;
    bool has_policy = false;

    while (parser->current.kind != TOKEN_RBRACE) {
        Token section = parser->current;
        bool* seen;

        switch (section.kind) {
            case TOKEN_RESOURCE: seen = &has_resource; break;
            case TOKEN_THREAD:   seen = &has_thread;   break;
            case TOKEN_EXECUTE:  seen = &has_execute;  break;
            case TOKEN_POLICY:   seen = &has_policy;   break;
            default:
                return fail_expected(parser, "a section or '}'");
        }

        if (*seen) {
            return fail(parser, section, "duplicate '%.*s' section", TOKEN_TEXT(section));
        }
        *seen = true;
        next_token(parser);

        bool ok;
        if (section.kind == TOKEN_RESOURCE) {
            ok = parse_declarations(parser, scenario, scenario_add_resource, "resource");
        } else if (section.kind == TOKEN_THREAD) {
            ok = parse_declarations(parser, scenario, scenario_add_thread, "thread");
        } else if (section.kind == TOKEN_EXECUTE) {
            ok = parse_execute(parser, scenario);
        } else {
            ok = parse_policy(parser, scenario);
        }
        if (!ok) {
            return false;
        }
    }

    const char* missing = !has_resource ? "resource"
                        : !has_thread   ? "thread"
                        : !has_execute  ? "execute"
                        : !has_policy   ? "policy"
                        : NULL;
    if (missing != NULL) {
        return fail(parser, parser->current, "scenario is missing '%s'", missing);
    }
    next_token(parser); //'}'
    return true;
}

// ---- public interface ----

void parser_init(Parser* parser, const char* source) {
    lexer_init(&parser->lexer, source);
    parser->scenarios_parsed = 0;
    parser->failed = false;
    parser->error[0] = '\0';
    next_token(parser);
}

ParseStatus parser_next_scenario(Parser* parser, Scenario** scenario) {
    *scenario = NULL;

    if (parser->failed) {
        return PARSE_FAILED;
    }

    if (parser->current.kind == TOKEN_EOF) {
        if (parser->scenarios_parsed > 0) {
            return PARSE_END;
        }
        fail(parser, parser->current, "the file has no scenario");
        return PARSE_FAILED;
    }

    Scenario* parsed = scenario_create();
    if (parsed == NULL) {
        fail(parser, parser->current, "out of memory");
        return PARSE_FAILED;
    }

    if (!parse_scenario(parser, parsed)) {
        scenario_destroy(parsed);
        return PARSE_FAILED;
    }

    parser->scenarios_parsed++;
    *scenario = parsed;
    return PARSE_PASS;
}