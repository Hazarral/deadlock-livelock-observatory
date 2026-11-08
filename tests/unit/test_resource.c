#include <assert.h>
#include <errno.h>
#include <stdio.h>

#include <resource.h>
#include <constants.h>

static void test_create_resource(void) {
    Resource* resource = create_resource(42);

    assert(resource != NULL);
    assert(resource->resource_id == 42);
    assert(resource->owner_thread_id == UNINITIALIZED_OWNER_ID);

    int result = destroy_resource(resource);
    assert(result == 0);
}

static void test_destroy_resource(void) {
    Resource* resource = create_resource(1);

    assert(resource != NULL);

    int result = destroy_resource(resource);
    assert(result == 0);

    int null_result = destroy_resource(NULL);
    assert(null_result == EINVAL);
}

static void test_lock_unlock(void) {
    Resource* resource = create_resource(1);

    assert(resource != NULL);

    int lock_result = lock(resource);
    assert(lock_result == 0);

    int unlock_result = unlock(resource);
    assert(unlock_result == 0);

    int destroy_result = destroy_resource(resource);
    assert(destroy_result == 0);
}

static void test_null_resource(void) {
    int lock_result = lock(NULL);
    int unlock_result = unlock(NULL);
    int destroy_result = destroy_resource(NULL);

    assert(lock_result == EINVAL);
    assert(unlock_result == EINVAL);
    assert(destroy_result == EINVAL);
}

int main(void) {
    test_create_resource();
    printf("PASS test_create_resource\n");

    test_destroy_resource();
    printf("PASS test_destroy_resource\n");
    
    test_lock_unlock();
    printf("PASS test_lock_unlock\n");

    test_null_resource();
    printf("PASS test_null_resource\n");

    printf("All unit resource tests passed!\n");

    return 0;
}