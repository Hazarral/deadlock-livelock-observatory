#include <assert.h>
#include <errno.h>
#include <stdio.h>

#include "resource.h"
#include "constants.h"
#include "wfg.h"

void test_null_resource(void) {
    int lock_result = lock(NULL);
    int unlock_result = unlock(NULL);
    int destroy_result = destroy_resource(NULL);

    assert(lock_result == EINVAL);
    assert(unlock_result == EINVAL);
    assert(destroy_result == EINVAL);

    printf("[PASS] null_resource\n");
}

void test_init_destroy() {
    WaitForGraph* wfg = wfg_init();
    assert(wfg != NULL);

    wfg_destroy(wfg);
    printf("[PASS] init_destroy\n");
}

void test_no_cycle() {
    WaitForGraph* wfg = wfg_init();
    int path[MAX_THREADS + 1];
    int path_length = 0;

    assert(wfg != NULL);

    int result = wfg_add_dependency(wfg, 0, 1);
    assert(result == 0);

    result = wfg_add_dependency(wfg, 1, 2);
    assert(result == 0);

    assert(wfg_detect_cycle(wfg, path, &path_length, MAX_THREADS + 1) == 0);

    wfg_destroy(wfg);
    printf("[PASS] no_cycle\n");
}

void test_simple_cycle() {
    WaitForGraph* wfg = wfg_init();
    int path[MAX_THREADS + 1];
    int path_length = 0;

    assert(wfg != NULL);

    int result = wfg_add_dependency(wfg, 0, 1);
    assert(result == 0);

    result = wfg_add_dependency(wfg, 1, 2);
    assert(result == 0);

    result = wfg_add_dependency(wfg, 2, 0);
    assert(result == 0);

    assert(wfg_detect_cycle(wfg, path, &path_length, MAX_THREADS + 1) == EDEADLK);

    assert(path_length == 4);
    assert(path[0] == path[path_length - 1]);

    wfg_destroy(wfg);
    printf("[PASS] simple_cycle\n");
}

void test_self_cycle() {
    WaitForGraph* wfg = wfg_init();
    int path[MAX_THREADS + 1];
    int path_length = 0;

    assert(wfg != NULL);

    int result = wfg_add_dependency(wfg, 0, 0);
    assert(result == 0);

    assert(wfg_detect_cycle(wfg, path, &path_length, MAX_THREADS + 1) == EDEADLK);

    assert(path_length == 2);
    assert(path[0] == 0);
    assert(path[1] == 0);

    wfg_destroy(wfg);
    printf("[PASS] self_cycle\n");
}

void test_remove_dependency() {
    WaitForGraph* wfg = wfg_init();
    int path[MAX_THREADS + 1];
    int path_length = 0;

    assert(wfg != NULL);

    int result = wfg_add_dependency(wfg, 0, 1);
    assert(result == 0);

    result = wfg_add_dependency(wfg, 1, 0);
    assert(result == 0);

    assert(wfg_detect_cycle(wfg, path, &path_length, MAX_THREADS + 1) == EDEADLK);

    result = wfg_remove_dependency(wfg, 0, 1);
    assert(result == 0);

    assert(wfg_detect_cycle(wfg, path, &path_length, MAX_THREADS + 1) == 0);

    wfg_destroy(wfg);
    printf("[PASS] remove_dependency\n");
}

void test_clear() {
    WaitForGraph* wfg = wfg_init();
    int path[MAX_THREADS + 1];
    int path_length = 0;

    assert(wfg != NULL);

    int result = wfg_add_dependency(wfg, 0, 1);
    assert(result == 0);

    result = wfg_add_dependency(wfg, 1, 0);
    assert(result == 0);

    assert(wfg_detect_cycle(wfg, path, &path_length, MAX_THREADS + 1) == EDEADLK);

    wfg_clear(wfg, 0);

    assert(wfg_detect_cycle(wfg, path, &path_length, MAX_THREADS + 1) == 0);

    wfg_destroy(wfg);
    printf("[PASS] clear\n");
}

void test_consistency(void) {
    WaitForGraph* wfg = wfg_init();
    char error[128] = "";

    assert(wfg != NULL);
    assert(wfg_check_consistency(wfg, error, sizeof(error)) == 0);

    assert(wfg_add_dependency(wfg, 0, 1) == 0);
    assert(wfg_check_consistency(wfg, error, sizeof(error)) == 0);

    //A waiter must not have two owners in this manager
    pthread_mutex_lock(&wfg->wfgLock);
    wfg->adj[2][0] = true;
    pthread_mutex_unlock(&wfg->wfgLock);

    assert(wfg_check_consistency(wfg, error, sizeof(error)) == EINVAL);
    assert(error[0] != '\0');

    //Self-waiting is not a valid manager state either
    wfg_clear(wfg, 0);
    assert(wfg_add_dependency(wfg, 0, 0) == 0);
    assert(wfg_check_consistency(wfg, error, sizeof(error)) == EINVAL);

    wfg_destroy(wfg);
    printf("[PASS] consistency\n");
}

int main(void) {
    test_null_resource();
    test_init_destroy();
    test_no_cycle();
    test_simple_cycle();
    test_self_cycle();
    test_remove_dependency();
    test_clear();
    test_consistency();

    printf("=========================\n");
    printf("All tests passed successfully!\n");

    return 0;
}
