#include <assert.h>
#include <errno.h>
#include <stdio.h>

#include <resource.h>
#include <constants.h>
#include <wfg.h>

void test_create_resource(void) {
    Resource* resource = create_resource(42);

    assert(resource != NULL);
    assert(resource->resource_id == 42);
    assert(resource->owner_thread_id == UNINITIALIZED_OWNER_ID);

    int result = destroy_resource(resource);
    assert(result == 0);

    printf("[PASS] create_resource\n");
}

void test_destroy_resource(void) {
    Resource* resource = create_resource(1);

    assert(resource != NULL);

    int result = destroy_resource(resource);
    assert(result == 0);

    int null_result = destroy_resource(NULL);
    assert(null_result == EINVAL);

    printf("[PASS] destroy_resource\n");
}

void test_lock_unlock(void) {
    Resource* resource = create_resource(1);

    assert(resource != NULL);

    int lock_result = lock(resource);
    assert(lock_result == 0);

    int unlock_result = unlock(resource);
    assert(unlock_result == 0);

    int destroy_result = destroy_resource(resource);
    assert(destroy_result == 0);

    printf("[PASS] lock_unlock\n");
}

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
    WaitForGraph wfg;

    assert(wfg_init(&wfg) == true);
    wfg_destroy(&wfg);
    printf("[PASS] init_destroy\n");
}

void test_no_cycle() {
    WaitForGraph wfg;
    int path[MAX_THREADS + 1];
    int path_length = 0;

    assert(wfg_init(&wfg));

    // 0 -> 1 -> 2
    wfg_add_dependency(&wfg, 0, 1);
    wfg_add_dependency(&wfg, 1, 2);

    assert(wfg_detect_cycle(&wfg, path, &path_length,
                           MAX_THREADS + 1) == false);

    wfg_destroy(&wfg);

    printf("[PASS] no_cycle\n");
}

void test_simple_cycle() {
    WaitForGraph wfg;
    int path[MAX_THREADS + 1];
    int path_length = 0;

    assert(wfg_init(&wfg));

    // 0 -> 1 -> 2 -> 0
    wfg_add_dependency(&wfg, 0, 1);
    wfg_add_dependency(&wfg, 1, 2);
    wfg_add_dependency(&wfg, 2, 0);

    assert(wfg_detect_cycle(&wfg, path, &path_length,
                           MAX_THREADS + 1) == true);

    assert(path_length == 4);

    // Check that the cycle starts and ends at the same node
    assert(path[0] == path[path_length - 1]);

    wfg_destroy(&wfg);

    printf("[PASS] simple_cycle\n");
}

void test_self_cycle() {
    WaitForGraph wfg;
    int path[MAX_THREADS + 1];
    int path_length = 0;

    assert(wfg_init(&wfg));

    // 0 -> 0
    wfg_add_dependency(&wfg, 0, 0);

    assert(wfg_detect_cycle(&wfg, path, &path_length,
                           MAX_THREADS + 1) == true);

    assert(path_length == 2);
    assert(path[0] == 0);
    assert(path[1] == 0);

    wfg_destroy(&wfg);

    printf("[PASS] self_cycle\n");
}

void test_remove_dependency() {
    WaitForGraph wfg;
    int path[MAX_THREADS + 1];
    int path_length = 0;

    assert(wfg_init(&wfg));

    // Create a cycle
    wfg_add_dependency(&wfg, 0, 1);
    wfg_add_dependency(&wfg, 1, 0);

    assert(wfg_detect_cycle(&wfg, path, &path_length,
                           MAX_THREADS + 1) == true);

    // Remove one edge
    wfg_remove_dependency(&wfg, 0, 1);

    assert(wfg_detect_cycle(&wfg, path, &path_length,
                           MAX_THREADS + 1) == false);

    wfg_destroy(&wfg);

    printf("[PASS] remove_dependency\n");
}

void test_clear() {
    WaitForGraph wfg;
    int path[MAX_THREADS + 1];
    int path_length = 0;

    assert(wfg_init(&wfg));

    wfg_add_dependency(&wfg, 0, 1);
    wfg_add_dependency(&wfg, 1, 0);

    assert(wfg_detect_cycle(&wfg, path, &path_length,
                           MAX_THREADS + 1) == true);
    wfg_clear(&wfg, 0);

    assert(wfg_detect_cycle(&wfg, path, &path_length,
                           MAX_THREADS + 1) == false);

    wfg_destroy(&wfg);
    printf("[PASS] clear\n");
}

int main(void) {
    test_create_resource();
    test_destroy_resource();
    test_lock_unlock();
    test_null_resource();
    test_init_destroy();
    test_no_cycle();
    test_simple_cycle();
    test_self_cycle();
    test_remove_dependency();
    test_clear();

    printf("=========================\n");
    printf("All tests passed successfully!\n");

    return 0;
}