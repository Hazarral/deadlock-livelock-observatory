//Build:  cmake -B build && cmake --build build
//Run:    ./build/resource_manager_demo              two threads take resources in the SAME order, both finish
//        ./build/resource_manager_demo --deadlock   two threads take resources in OPPOSITE order, deadlock is detected
//

//nanosleep is POSIX, and CMAKE_C_EXTENSIONS is OFF
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <obs_log.h>
#include <resource_manager.h>
#include <wfg.h>

//pthread_create passes one void* to a thread, so everything a thread needs goes into one struct
typedef struct {
    ResourceManager* rm;
    int thread_id;      //must be unique, 0 to MAX_THREADS - 1
    int first_resource; //resource ids, as given to rm_add_resource
    int second_resource;
} Job;

static void sleep_ms(long ms) {
    struct timespec ts = { 0, ms * 1000000L };
    nanosleep(&ts, NULL);
}

//What a thread does: take two resources, use them, give them back
static void* run(void* arg) {
    Job* job = (Job*)arg;

    //rm_acquire blocks until the resource is ours, 0 means success
    if (rm_acquire(job->rm, job->thread_id, job->first_resource) != 0) {
        return NULL;
    }
    printf("thread %d holds resource %d\n", job->thread_id, job->first_resource);

    //Pretend to work, this gives the other thread time to take its first resource
    //Without it the deadlock mode would only deadlock some of the time
    sleep_ms(100);

    if (rm_acquire(job->rm, job->thread_id, job->second_resource) != 0) {
        return NULL;
    }
    printf("thread %d holds resources %d and %d\n", job->thread_id, job->first_resource, job->second_resource);

    //Release with the same thread_id that acquired, otherwise rm_release returns EPERM
    rm_release(job->rm, job->thread_id, job->second_resource);
    rm_release(job->rm, job->thread_id, job->first_resource);
    printf("thread %d finished\n", job->thread_id);

    return NULL;
}

int main(int argc, char** argv) {
    int deadlock_mode = (argc > 1 && strcmp(argv[1], "--deadlock") == 0);

    //0. Console + JSON log. Every interesting event goes to both.
    if (obs_log_init("observatory.jsonl", true) != 0) {
        fprintf(stderr, "obs_log_init failed, continuing without logging\n");
    }

    //1. The wait-for graph, it records who is waiting for whom (optional, pass NULL to rm_create to skip)
    WaitForGraph* wfg = wfg_init();
    if (wfg == NULL) {
        fprintf(stderr, "wfg_init failed\n");
        obs_log_close();
        return 1;
    }

    //2. The manager, capacity 0 means the default, the buffer doubles whenever it is full
    //The policy decides how requests are handled, it can also be changed later with rm_set_policy
    //The manager only stores the policy pointer, so the policy must outlive the manager
    ResourceManager* rm = rm_create(0, &rm_blocking_policy, wfg);
    if (rm == NULL) {
        fprintf(stderr, "rm_create failed\n");
        wfg_destroy(wfg);
        obs_log_close();
        return 1;
    }

    //3. Register the resources, the number is the id you pick for it
    if (rm_add_resource(rm, 1) != 0 || rm_add_resource(rm, 2) != 0) {
        fprintf(stderr, "rm_add_resource failed\n");
        rm_destroy(rm);
        wfg_destroy(wfg);
        obs_log_close();
        return 1;
    }

    //4. Start the threads
    //Safe mode: both take resource 1 and then resource 2, so one simply waits for the other
    //Deadlock mode: thread 1 takes them in the opposite order, so each ends up waiting for the other
    Job job_a = { rm, 0, 1, 2 };
    Job job_b = { rm, 1, deadlock_mode ? 2 : 1, deadlock_mode ? 1 : 2 };
    pthread_t thread_a;
    pthread_t thread_b;

    pthread_create(&thread_a, NULL, run, &job_a);
    pthread_create(&thread_b, NULL, run, &job_b);

    if (!deadlock_mode) {
        //5. Wait for the threads, then clean up in reverse order of creation
        pthread_join(thread_a, NULL);
        pthread_join(thread_b, NULL);

        rm_destroy(rm); //fails if a resource is still locked
        wfg_destroy(wfg); //the manager does not own the graph, so we destroy it ourselves
        obs_log_close();
        return 0;
    }

    //Deadlock mode: nothing detects deadlocks automatically yet, so main plays the Detector
    //and checks the wait-for graph for a cycle every 100 ms (for up to 5 seconds)
    int path[MAX_THREADS + 1];
    int path_length = 0;

    for (int i = 0; i < 50; i++) {
        sleep_ms(100);

        if (wfg_detect_cycle(wfg, path, &path_length, MAX_THREADS + 1) == EDEADLK) {
            printf("DEADLOCK detected:");
            for (int k = 0; k < path_length; k++) {
                printf(" T%d", path[k]);
            }
            printf("\n");

            //Nothing can free the stuck threads (there is no recovery yet)
            //so we simply exit, which ends them, and skip the cleanup on purpose
            obs_log_close();
            return 0;
        }
    }

    printf("no deadlock found\n");
    obs_log_close();
    return 1;
}
