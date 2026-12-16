//clock_gettime is POSIX, and CMAKE_C_EXTENSIONS is OFF
#define _POSIX_C_SOURCE 200809L

#include "obs_log.h"

#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static FILE* log_file = NULL;
static bool log_console = false;
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;
static struct timespec log_start = { 0, 0 };
static bool is_enabled = false;

bool is_obs_log_enabled(void) {
    return is_enabled;
}

void obs_log_enable(bool value) {
    is_enabled = value;
}

static double elapsed_ms(void) {
    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        return 0.0;
    }

    return (double)(now.tv_sec - log_start.tv_sec) * 1000.0
         + (double)(now.tv_nsec - log_start.tv_nsec) / 1000000.0;
}

static void json_escape(FILE* out, const char* text) {
    const unsigned char* p = (const unsigned char*)text;

    while (*p != '\0') {
        switch (*p) {
            case '"':  fputs("\\\"", out); break;
            case '\\': fputs("\\\\", out); break;
            case '\b': fputs("\\b", out); break;
            case '\f': fputs("\\f", out); break;
            case '\n': fputs("\\n", out); break;
            case '\r': fputs("\\r", out); break;
            case '\t': fputs("\\t", out); break;
            default:
                if (*p < 0x20) {
                    fprintf(out, "\\u%04x", *p);
                } else {
                    fputc(*p, out);
                }
                break;
        }
        p++;
    }
}

static void append_format(char* buffer, size_t capacity, size_t* used, const char* fmt, ...) {
    if (*used >= capacity) {
        return;
    }

    va_list args;
    va_start(args, fmt);
    int written = vsnprintf(buffer + *used, capacity - *used, fmt, args);
    va_end(args);

    if (written < 0) {
        return;
    }

    *used += (size_t)written;
    if (*used >= capacity) {
        *used = capacity - 1;
    }
}

//Caller must hold log_mutex
static void emit(const char* tag, const char* console_text,
                 const char* event, const char* fields) {
    double ts = elapsed_ms();

    if (log_console) {
        fprintf(stdout, "%9.3f [%-8s] %s\n", ts, tag, console_text);
        fflush(stdout);
    }

    if (log_file != NULL) {
        fprintf(log_file, "{\"ts_ms\":%.3f,\"event\":\"%s\"", ts, event);
        if (fields != NULL && fields[0] != '\0') {
            fputc(',', log_file);
            fputs(fields, log_file);
        }
        fputs("}\n", log_file);
        fflush(log_file);
    }
}

int obs_log_init(const char* path, bool mirror_console) {
    pthread_mutex_lock(&log_mutex);

    if (log_file != NULL) {
        fclose(log_file);
        log_file = NULL;
    }

    log_console = mirror_console;
    clock_gettime(CLOCK_MONOTONIC, &log_start);

    if (path != NULL) {
        log_file = fopen(path, "w");
        if (log_file == NULL) {
            int err = errno;
            //Console output stays enabled even if the file cannot be opened
            pthread_mutex_unlock(&log_mutex);
            return err;
        }
    }

    pthread_mutex_unlock(&log_mutex);
    return 0;
}

void obs_log_close(void) {
    if (!is_enabled) {
        return;
    } 

    pthread_mutex_lock(&log_mutex);

    if (log_file != NULL) {
        fclose(log_file);
        log_file = NULL;
    }
    log_console = false;

    pthread_mutex_unlock(&log_mutex);
}

void obs_log_acquire(int thread_id, int resource_id, int result) {
    if (!is_enabled) {
        return;
    } 
    
    char console[160];
    char fields[160];

    if (result == 0) {
        snprintf(console, sizeof(console), "T%d acquired R%d", thread_id, resource_id);
    } else {
        snprintf(console, sizeof(console), "T%d acquire R%d failed (err=%d)",
                 thread_id, resource_id, result);
    }

    snprintf(fields, sizeof(fields), "\"thread\":%d,\"resource\":%d,\"result\":%d",
             thread_id, resource_id, result);

    pthread_mutex_lock(&log_mutex);
    emit("ACQUIRE", console, "acquire", fields);
    pthread_mutex_unlock(&log_mutex);
}

void obs_log_release(int thread_id, int resource_id, int result) {
    if (!is_enabled) {
        return;
    } 

    char console[160];
    char fields[160];

    if (result == 0) {
        snprintf(console, sizeof(console), "T%d released R%d", thread_id, resource_id);
    } else {
        snprintf(console, sizeof(console), "T%d release R%d failed (err=%d)",
                 thread_id, resource_id, result);
    }

    snprintf(fields, sizeof(fields), "\"thread\":%d,\"resource\":%d,\"result\":%d",
             thread_id, resource_id, result);

    pthread_mutex_lock(&log_mutex);
    emit("RELEASE", console, "release", fields);
    pthread_mutex_unlock(&log_mutex);
}

void obs_log_wfg_add(int waiter, int owner) {
    if (!is_enabled) {
        return;
    } 

    char console[160];
    char fields[160];

    snprintf(console, sizeof(console), "add T%d -> T%d", waiter, owner);
    snprintf(fields, sizeof(fields), "\"waiter\":%d,\"owner\":%d", waiter, owner);

    pthread_mutex_lock(&log_mutex);
    emit("WFG", console, "wfg_add", fields);
    pthread_mutex_unlock(&log_mutex);
}

void obs_log_wfg_remove(int waiter, int owner) {
    if (!is_enabled) {
        return;
    } 

    char console[160];
    char fields[160];

    snprintf(console, sizeof(console), "remove T%d -> T%d", waiter, owner);
    snprintf(fields, sizeof(fields), "\"waiter\":%d,\"owner\":%d", waiter, owner);

    pthread_mutex_lock(&log_mutex);
    emit("WFG", console, "wfg_remove", fields);
    pthread_mutex_unlock(&log_mutex);
}

void obs_log_wfg_clear(int waiter) {
    if (!is_enabled) {
        return;
    } 

    char console[160];
    char fields[160];

    snprintf(console, sizeof(console), "clear wait edges of T%d", waiter);
    snprintf(fields, sizeof(fields), "\"waiter\":%d", waiter);

    pthread_mutex_lock(&log_mutex);
    emit("WFG", console, "wfg_clear", fields);
    pthread_mutex_unlock(&log_mutex);
}

void obs_log_banker(int thread_id, int resource_id, int safe, int result) {
    if (!is_enabled) {
        return;
    } 

    const char* safe_console = safe < 0 ? "unknown" : (safe ? "safe" : "unsafe");
    const char* safe_json = safe < 0 ? "null" : (safe ? "true" : "false");
    char console[192];
    char fields[192];

    snprintf(console, sizeof(console), "T%d R%d %s (result=%d)",
             thread_id, resource_id, safe_console, result);
    snprintf(fields, sizeof(fields),
             "\"thread\":%d,\"resource\":%d,\"safe\":%s,\"result\":%d",
             thread_id, resource_id, safe_json, result);

    pthread_mutex_lock(&log_mutex);
    emit("BANKER", console, "banker", fields);
    pthread_mutex_unlock(&log_mutex);
}

void obs_log_retry(int thread_id, int resource_id, int attempt, int limit, int owner) {
    if (!is_enabled) {
        return;
    } 
    
    char console[192];
    char fields[192];

    snprintf(console, sizeof(console), "T%d R%d attempt %d/%d owner=T%d",
             thread_id, resource_id, attempt, limit, owner);
    snprintf(fields, sizeof(fields),
             "\"thread\":%d,\"resource\":%d,\"attempt\":%d,\"limit\":%d,\"owner\":%d",
             thread_id, resource_id, attempt, limit, owner);

    pthread_mutex_lock(&log_mutex);
    emit("RETRY", console, "retry", fields);
    pthread_mutex_unlock(&log_mutex);
}

void obs_log_retry_giveup(int thread_id, int resource_id, int attempts) {
    if (!is_enabled) {
        return;
    } 
    
    char console[192];
    char fields[192];

    snprintf(console, sizeof(console), "T%d R%d gave up after %d attempts",
             thread_id, resource_id, attempts);
    snprintf(fields, sizeof(fields),
             "\"thread\":%d,\"resource\":%d,\"attempts\":%d",
             thread_id, resource_id, attempts);

    pthread_mutex_lock(&log_mutex);
    emit("RETRY", console, "retry_giveup", fields);
    pthread_mutex_unlock(&log_mutex);
}

void obs_log_worker_retry(int thread_id, int resource_id, int result, int retry, int yield, bool will_retry) {
    if (!is_enabled) {
        return;
    } 
    
    char console[192];
    char fields[192];

    snprintf(console, sizeof(console), "T%d %s R%d (err=%d retry=%d yield=%d)",
             thread_id, will_retry ? "retrying to acquire" : "failed to acquire",
             resource_id, result, retry, yield);
    snprintf(fields, sizeof(fields),
             "\"thread\":%d,\"resource\":%d,\"result\":%d,\"retry\":%d,\"yield\":%d",
             thread_id, resource_id, result, retry, yield);

    pthread_mutex_lock(&log_mutex);
    emit("WORKER", console, "worker_retry", fields);
    pthread_mutex_unlock(&log_mutex);
}

void obs_log_wfg_adjacency(int waiter, const int* owners, int owner_count) {
    if (!is_enabled || owners == NULL || owner_count <= 0) {
        return;
    }

    char console[512];
    char fields[1024];
    size_t cpos = 0;
    size_t fpos = 0;

    append_format(console, sizeof(console), &cpos, "T%d -> [", waiter);
    append_format(fields, sizeof(fields), &fpos, "\"waiter\":%d,\"owners\":[", waiter);

    for (int i = 0; i < owner_count; i++) {
        append_format(console, sizeof(console), &cpos, "%sT%d", i == 0 ? "" : ", ", owners[i]);
        append_format(fields, sizeof(fields), &fpos, "%s%d", i == 0 ? "" : ",", owners[i]);
    }

    append_format(console, sizeof(console), &cpos, "]");
    append_format(fields, sizeof(fields), &fpos, "]");

    pthread_mutex_lock(&log_mutex);
    emit("WFG", console, "wfg_adjacency", fields);
    pthread_mutex_unlock(&log_mutex);
}

void obs_log_wfg_consistency(bool consistent, const char* detail) {
    if (!is_enabled) {
        return;
    }

    char console[256];
    if (consistent) {
        snprintf(console, sizeof(console), "consistency ok");
    } else {
        snprintf(console, sizeof(console), "consistency FAILED: %s",
                 detail != NULL ? detail : "unknown");
    }

    pthread_mutex_lock(&log_mutex);
    double ts = elapsed_ms();

    if (log_console) {
        fprintf(stdout, "%9.3f [%-8s] %s\n", ts, "WFG", console);
        fflush(stdout);
    }

    if (log_file != NULL) {
        fprintf(log_file,
                "{\"ts_ms\":%.3f,\"event\":\"wfg_consistency\",\"consistent\":%s,\"detail\":\"",
                ts, consistent ? "true" : "false");
        json_escape(log_file, detail != NULL ? detail : "");
        fputs("\"}\n", log_file);
        fflush(log_file);
    }

    pthread_mutex_unlock(&log_mutex);
}

void obs_log_message(const char* component, const char* fmt, ...) {
    if (!is_enabled) {
        return;
    }
    
    char message[1024];
    va_list args;

    va_start(args, fmt);
    vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);

    const char* tag = component != NULL ? component : "APP";

    pthread_mutex_lock(&log_mutex);
    double ts = elapsed_ms();

    if (log_console) {
        fprintf(stdout, "%9.3f [%-8s] %s\n", ts, tag, message);
        fflush(stdout);
    }

    if (log_file != NULL) {
        fprintf(log_file, "{\"ts_ms\":%.3f,\"event\":\"message\",\"component\":\"", ts);
        json_escape(log_file, tag);
        fputs("\",\"message\":\"", log_file);
        json_escape(log_file, message);
        fputs("\"}\n", log_file);
        fflush(log_file);
    }

    pthread_mutex_unlock(&log_mutex);
}
