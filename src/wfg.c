#include <stdio.h>
#include <string.h>
#include "wfg.h"

//will implement later
static bool dfs(WaitForGraph* wfg, int current, int* visited, int* in_stack, int* path, int* path_length, int path_capacity) {}
void wfg_init(WaitForGraph* wfg) {}
void wfg_destroy(WaitForGraph* wfg) {}
void wfg_add_dependency(WaitForGraph* wfg, int waiter_tid, int owner_tid) {}
void wfg_remove_dependency(WaitForGraph* wfg, int waiter_tid, int owner_tid) {}
void wfg_clear(WaitForGraph* wfg, int waiter_tid) {}
bool wfg_detect_cycle(WaitForGraph* wfg, int* cycle_path, int* path_length, int path_capacity) { return false; }
