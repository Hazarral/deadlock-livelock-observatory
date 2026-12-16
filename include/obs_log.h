#ifndef OBS_LOG_H
#define OBS_LOG_H

#include <stdbool.h>

//Initializes the logger. path may be NULL when only terminal output is wanted.
//The log file is truncated. mirror_console controls the human-readable stdout copy.
//Returns 0 on success, otherwise an errno value.
int obs_log_init(const char* path, bool mirror_console);

//Flushes and closes the file sink. Safe to call when not initialized.
void obs_log_close(void);

//Getter of is_enabled flag
bool is_obs_log_enabled(void);

//Set the is_enabled static flag
void obs_log_enable(bool value);

//Resource manager events
void obs_log_acquire(int thread_id, int resource_id, int result);
void obs_log_release(int thread_id, int resource_id, int result);

//Wait-for-graph events
void obs_log_wfg_add(int waiter, int owner);
void obs_log_wfg_remove(int waiter, int owner);
void obs_log_wfg_clear(int waiter);

//Full adjacency list for one waiter
void obs_log_wfg_adjacency(int waiter, const int* owners, int owner_count);

//Structural consistency result for the whole graph
void obs_log_wfg_consistency(bool consistent, const char* detail);

//Banker's algorithm decision
//safe: 1 = safe, 0 = unsafe, -1 = not evaluated (the resource was not available)
void obs_log_banker(int thread_id, int resource_id, int safe, int result);

//Bounded retry policy
void obs_log_retry(int thread_id, int resource_id, int attempt, int limit, int owner);
void obs_log_retry_giveup(int thread_id, int resource_id, int attempts);

//Worker retry counter
void obs_log_worker_retry(int thread_id, int resource_id, int result, int retry, int yield, bool will_retry);

//Free-form event: human-readable on the console, structured JSON in the file
void obs_log_message(const char* component, const char* fmt, ...);

#endif // OBS_LOG_H
