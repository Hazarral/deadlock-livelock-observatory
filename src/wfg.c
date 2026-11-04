#include <stdio.h>
#include <string.h>
#include "wfg.h"

//will implement later
static bool dfs(WaitForGraph* wfg, int current, int* visited, int* in_stack, int* path, int* path_length, int path_capacity) {}
void wfg_init(WaitForGraph* wfg) {}
void wfg_destroy(WaitForGraph* wfg) {}
void wfg_addDependency(WaitForGraph* wfg, int waiter_tid, int owner_tid) {}
void wfg_removeDependency(WaitForGraph* wfg, int waiter_tid, int owner_tid) {}
void wfg_clear(WaitForGraph* wfg, int waiter_tid) {}
bool wfg_detectCycle(WaitForGraph* wfg, int* cycle_path, int* path_length, int path_capacity) { return false; }
