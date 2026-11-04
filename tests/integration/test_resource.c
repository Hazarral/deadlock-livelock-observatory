#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>

#include <constants.h>
#include <resource.h>

#define NUM_THREADS 4
#define INCREMENTS_PER_THREAD 100000

typedef struct {
    Resource* resource;
    long* counter;
} WorkerArgs;

static void* worker(void* arg) {
    WorkerArgs* args = (WorkerArgs*)arg;

    for (int i = 0; i < INCREMENTS_PER_THREAD; i++) {
        assert(lock(args->resource) == 0);
        (*args->counter)++;
        assert(unlock(args->resource) == 0);
    }

    return NULL;
}

static void test_mutual_exclusion(void) {
    Resource* resource = create_resource(2);
    long counter = 0;
    WorkerArgs args = { resource, &counter };
    pthread_t threads[NUM_THREADS];

    assert(resource != NULL);

    for (int i = 0; i < NUM_THREADS; i++) {
        assert(pthread_create(&threads[i], NULL, worker, &args) == 0);
    }
    for (int i = 0; i < NUM_THREADS; i++) {
        assert(pthread_join(threads[i], NULL) == 0);
    }

    assert(counter == (long)NUM_THREADS * INCREMENTS_PER_THREAD);
    assert(destroy_resource(resource) == 0);
}

int main(void) {
    test_mutual_exclusion();
    printf("PASS test_mutual_exclusion\n");

    printf("All integration resource tests passed\n");
    return 0;
}
