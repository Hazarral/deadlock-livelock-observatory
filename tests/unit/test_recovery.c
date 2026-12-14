#include <assert.h>
#include <errno.h>
#include <stdio.h>

#include "constants.h"
#include "recovery.h"

static ResourceManager* make_rm(void) {
    ResourceManager* rm = rm_create(0, NULL, NULL);
    assert(rm != NULL);
    for (int r = 0; r < 4; r++) assert(rm_add_resource(rm, r) == 0);
    return rm;
}

static void destroy_rm(ResourceManager* rm, const int* owners) {
    for (int r = 0; r < 4; r++) {
        if (owners[r] >= 0) assert(rm_release(rm, owners[r], r) == 0);
    }
    assert(rm_destroy(rm) == 0);
}

static void test_fewest_resources_wins(void) {
    //thread 0 holds one resource, thread 1 holds two
    ResourceManager* rm = make_rm();
    assert(rm_acquire(rm, 0, 0) == 0);
    assert(rm_acquire(rm, 1, 1) == 0);
    assert(rm_acquire(rm, 1, 2) == 0);
    RecoveryEngine* engine = recovery_init(rm);
    assert(engine != NULL);

    const int cycle[] = { 1, 0, 1 };
    assert(recovery_select_victim(engine, cycle, 3) == 0);

    assert(recovery_destroy(engine) == 0);
    destroy_rm(rm, (const int[]){ 0, 1, 1, -1 });
    printf("[PASS] fewest_resources_wins\n");
}

static void test_tie_takes_highest_id(void) {
    ResourceManager* rm = make_rm();
    for (int t = 0; t < 3; t++) assert(rm_acquire(rm, t, t) == 0);
    RecoveryEngine* engine = recovery_init(rm);
    assert(engine != NULL);

    const int cycle[] = { 2, 0, 1, 2 };
    assert(recovery_select_victim(engine, cycle, 4) == 2);

    assert(recovery_destroy(engine) == 0);
    destroy_rm(rm, (const int[]){ 0, 1, 2, -1 });
    printf("[PASS] tie_takes_highest_id\n");
}

static void test_cancel_victim(void) {
    ResourceManager* rm = make_rm();
    RecoveryEngine* engine = recovery_init(rm);
    assert(engine != NULL);

    assert(recovery_cancel_victim(engine, 5) == 0);
    assert(rm_is_cancelled(rm, 5));
    assert(!rm_is_cancelled(rm, 4));

    assert(recovery_destroy(engine) == 0);
    destroy_rm(rm, (const int[]){ -1, -1, -1, -1 });
    printf("[PASS] cancel_victim\n");
}

static void test_invalid_arguments(void) {
    assert(recovery_init(NULL) == NULL);
    assert(recovery_destroy(NULL) == EINVAL);
    assert(recovery_cancel_victim(NULL, 0) == EINVAL);

    ResourceManager* rm = make_rm();
    RecoveryEngine* engine = recovery_init(rm);
    assert(engine != NULL);
    const int cycle[] = { 0 };
    assert(recovery_select_victim(NULL, cycle, 1) == -1);
    assert(recovery_select_victim(engine, NULL, 1) == -1);
    assert(recovery_select_victim(engine, cycle, 0) == -1);
    assert(recovery_cancel_victim(engine, -1) == EINVAL);
    assert(recovery_cancel_victim(engine, MAX_THREADS) == EINVAL);

    assert(recovery_destroy(engine) == 0);
    destroy_rm(rm, (const int[]){ -1, -1, -1, -1 });
    printf("[PASS] invalid_arguments\n");
}

int main(void) {
    test_fewest_resources_wins();
    test_tie_takes_highest_id();
    test_cancel_victim();
    test_invalid_arguments();
    printf("All recovery tests passed\n");
    return 0;
}
