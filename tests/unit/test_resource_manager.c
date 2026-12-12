#include <assert.h>
#include <errno.h>
#include <stdio.h>

#include "constants.h"
#include "resource_manager.h"

static void test_create_destroy(void) {
    ResourceManager* rm = rm_create(0, NULL, NULL);

    assert(rm != NULL);
    assert(rm->count == 0);
    assert(rm->capacity == RM_DEFAULT_CAPACITY);
    assert(rm->policy == &rm_blocking_policy);
    assert(rm->wfg == NULL);
    assert(rm_destroy(rm) == 0);

    printf("[PASS] create_destroy\n");
}

static void test_buffer_doubles(void) {
    ResourceManager* rm = rm_create(2, NULL, NULL);
    assert(rm != NULL);
    assert(rm->capacity == 2);

    assert(rm_add_resource(rm, 0) == 0);
    assert(rm_add_resource(rm, 1) == 0);
    assert(rm->count == 2);
    assert(rm->capacity == 2); //full, but not grown yet

    assert(rm_add_resource(rm, 2) == 0);
    assert(rm->capacity == 4);

    for (int id = 3; id < 20; id++) {
        assert(rm_add_resource(rm, id) == 0);
    }

    //2 -> 4 -> 8 -> 16 -> 32
    assert(rm->count == 20);
    assert(rm->capacity == 32);

    //Every resource must still be reachable after the buffer moved
    for (int id = 0; id < 20; id++) {
        assert(rm_acquire(rm, 0, id) == 0);
        assert(rm_release(rm, 0, id) == 0);
    }

    assert(rm_destroy(rm) == 0);

    printf("[PASS] buffer_doubles\n");
}

static void test_duplicate_and_unknown(void) {
    ResourceManager* rm = rm_create(0, NULL, NULL);
    assert(rm != NULL);

    assert(rm_add_resource(rm, 7) == 0);
    assert(rm_add_resource(rm, 7) == EEXIST);
    assert(rm->count == 1);

    assert(rm_acquire(rm, 0, 99) == ENOENT);
    assert(rm_release(rm, 0, 99) == ENOENT);

    assert(rm_destroy(rm) == 0);

    printf("[PASS] duplicate_and_unknown\n");
}

static void test_acquire_release_owner(void) {
    ResourceManager* rm = rm_create(0, NULL, NULL);
    assert(rm != NULL);
    assert(rm_add_resource(rm, 1) == 0);

    assert(rm->resources[0]->owner_thread_id == UNINITIALIZED_OWNER_ID);

    assert(rm_acquire(rm, 3, 1) == 0);
    assert(rm->resources[0]->owner_thread_id == 3);

    //Only the owner can release
    assert(rm_release(rm, 4, 1) == EPERM);
    assert(rm->resources[0]->owner_thread_id == 3);

    assert(rm_release(rm, 3, 1) == 0);
    assert(rm->resources[0]->owner_thread_id == UNINITIALIZED_OWNER_ID);

    //Releasing a free resource is not allowed either
    assert(rm_release(rm, 3, 1) == EPERM);

    assert(rm_destroy(rm) == 0);

    printf("[PASS] acquire_release_owner\n");
}

static int counting_request_calls = 0;

static int counting_request(ResourceManager* rm, int thread_id, int resource_id) {
    (void)rm;
    (void)thread_id;
    (void)resource_id;
    counting_request_calls++;
    return 0;
}

static int counting_release(ResourceManager* rm, int thread_id, int resource_id) {
    (void)rm;
    (void)thread_id;
    (void)resource_id;
    return 0;
}

static void test_custom_policy(void) {
    const AllocationPolicy counting_policy = { counting_request, counting_release };
    ResourceManager* rm = rm_create(0, &counting_policy, NULL);
    assert(rm != NULL);
    assert(rm->policy == &counting_policy);

    assert(rm_acquire(rm, 0, 1) == 0);
    assert(counting_request_calls == 1);

    //Switching policy at runtime
    assert(rm_set_policy(rm, &rm_blocking_policy) == 0);
    assert(rm->policy == &rm_blocking_policy);

    const AllocationPolicy incomplete = { counting_request, NULL };
    assert(rm_set_policy(rm, &incomplete) == EINVAL);
    assert(rm_set_policy(rm, NULL) == EINVAL);
    assert(rm->policy == &rm_blocking_policy);

    assert(rm_destroy(rm) == 0);

    printf("[PASS] custom_policy\n");
}

static void test_null_and_invalid_arguments(void) {
    assert(rm_destroy(NULL) == EINVAL);
    assert(rm_add_resource(NULL, 1) == EINVAL);
    assert(rm_acquire(NULL, 0, 1) == EINVAL);
    assert(rm_release(NULL, 0, 1) == EINVAL);
    assert(rm_set_policy(NULL, &rm_blocking_policy) == EINVAL);

    ResourceManager* rm = rm_create(0, NULL, NULL);
    assert(rm != NULL);
    assert(rm_add_resource(rm, 1) == 0);
    assert(rm_acquire(rm, UNINITIALIZED_OWNER_ID, 1) == EINVAL);
    assert(rm_release(rm, UNINITIALIZED_OWNER_ID, 1) == EINVAL);
    assert(rm_destroy(rm) == 0);

    printf("[PASS] null_and_invalid_arguments\n");
}

static void test_try_lock_policy(void) {
    ResourceManager* rm = rm_create(0, &rm_try_lock_policy, NULL);
    assert(rm != NULL);
    assert(rm->policy == &rm_try_lock_policy);
    assert(rm_add_resource(rm, 1) == 0);

    //Free resource is taken at once, owner enforced like every policy
    assert(rm_acquire(rm, 0, 1) == 0);
    assert(rm->resources[0]->owner_thread_id == 0);

    //Held resource fails right away instead of blocking, owner untouched
    assert(rm_acquire(rm, 1, 1) == EBUSY);
    assert(rm->resources[0]->owner_thread_id == 0);

    assert(rm_acquire(rm, 1, 99) == ENOENT);
    assert(rm_release(rm, 1, 1) == EPERM);
    assert(rm_release(rm, 0, 1) == 0);
    assert(rm->resources[0]->owner_thread_id == UNINITIALIZED_OWNER_ID);

    //After the release the other thread gets it at once
    assert(rm_acquire(rm, 1, 1) == 0);
    assert(rm_release(rm, 1, 1) == 0);
    assert(rm_destroy(rm) == 0);

    printf("[PASS] try_lock_policy\n");
}

static void test_bounded_retry_policy(void) {
    ResourceManager* rm = rm_create(0, &rm_bounded_retry_policy, NULL);
    assert(rm != NULL);
    assert(rm->policy == &rm_bounded_retry_policy);
    assert(rm_add_resource(rm, 1) == 0);

    //Unknown resources fail at once, they are not retried until the bound
    assert(rm_acquire(rm, 1, 99) == ENOENT);

    assert(rm_acquire(rm, 0, 1) == 0);

    //Held resource is retried for a while, then the request gives up
    assert(rm_acquire(rm, 1, 1) == ETIMEDOUT);
    assert(rm->resources[0]->owner_thread_id == 0);

    assert(rm_release(rm, 0, 1) == 0);
    assert(rm_acquire(rm, 1, 1) == 0);
    assert(rm_release(rm, 1, 1) == 0);
    assert(rm_destroy(rm) == 0);

    printf("[PASS] bounded_retry_policy\n");
}

static void test_hold_and_wait_and_no_preemption_policies(void) {
    //Each name is its own policy object, not an alias of blocking
    assert(&rm_hold_and_wait_policy != &rm_blocking_policy);
    assert(&rm_no_preemption_policy != &rm_blocking_policy);
    assert(&rm_hold_and_wait_policy != &rm_no_preemption_policy);
    assert(&rm_try_lock_policy != &rm_bounded_retry_policy);

    const AllocationPolicy* policies[] = {
        &rm_hold_and_wait_policy,
        &rm_no_preemption_policy
    };

    //With no contention both waiting policies behave like blocking:
    //a thread may hold one resource while acquiring the next, and only
    //the owner can release either of them
    for (size_t p = 0; p < sizeof(policies) / sizeof(policies[0]); p++) {
        ResourceManager* rm = rm_create(0, policies[p], NULL);
        assert(rm != NULL);
        assert(rm_add_resource(rm, 1) == 0);
        assert(rm_add_resource(rm, 2) == 0);

        assert(rm_acquire(rm, 0, 1) == 0);
        assert(rm_acquire(rm, 0, 2) == 0);
        assert(rm_acquire(rm, 0, 99) == ENOENT);
        assert(rm_release(rm, 1, 2) == EPERM);
        assert(rm_release(rm, 0, 2) == 0);
        assert(rm_release(rm, 0, 1) == 0);
        assert(rm_destroy(rm) == 0);
    }

    printf("[PASS] hold_and_wait_and_no_preemption_policies\n");
}

int main(void) {
    test_create_destroy();
    test_buffer_doubles();
    test_duplicate_and_unknown();
    test_acquire_release_owner();
    test_custom_policy();
    test_null_and_invalid_arguments();
    test_try_lock_policy();
    test_bounded_retry_policy();
    test_hold_and_wait_and_no_preemption_policies();

    printf("All unit resource manager tests passed!\n");

    return 0;
}
