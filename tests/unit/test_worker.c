#include <assert.h>
#include <errno.h>
#include <stdio.h>

#include <resource.h>
#include <constants.h>
#include <wfg.h>
#include <allocation_policy.h>
#include <resource_manager.h>
#include <workload_generator.h>
#include <worker.h>

/*
 * File created by CLion on 7/11/2026
 * GLM-5.3 generated this test file.
 */

//ResourceManager is a dummy component, the policy only needs to exist
static int dummy_request(struct ResourceManager* rm, int thread_id, int resource_id) {
    (void)rm;
    (void)thread_id;
    (void)resource_id;
    return 0;
}

static int dummy_release(struct ResourceManager* rm, int thread_id, int resource_id) {
    (void)rm;
    (void)thread_id;
    (void)resource_id;
    return 0;
}

static AllocationPolicy dummy_policy = { dummy_request, dummy_release };

static WaitForGraph* make_wfg(void) {
    WaitForGraph* wfg = wfg_init();
    assert(wfg != NULL);
    return wfg;
}

static ResourceManager* make_rm(WaitForGraph* wfg) {
    ResourceManager* rm = rm_init(wfg, &dummy_policy);
    assert(rm != NULL);
    return rm;
}

static WorkloadGenerator* make_wg(ResourceManager* rm) {
    WorkloadGenerator* wg = wg_init(rm);
    assert(wg != NULL);
    return wg;
}

void test_generator_null_input(void) {
    assert(wg_init(NULL) == NULL);
    assert(wg_destroy(NULL) == EINVAL);
    assert(wg_fetch_next(NULL, 0) == NULL);

    assert(wg_generate_deadlock(NULL) == EINVAL);
    assert(wg_generate_livelock(NULL) == EINVAL);
    assert(wg_generate_starvation(NULL) == EINVAL);
    assert(wg_generate_low_traffic(NULL) == EINVAL);
    assert(wg_generate_high_traffic(NULL) == EINVAL);

    printf("[PASS] generator_null_input\n");
}

void test_generator_init_destroy(void) {
    WaitForGraph* wfg = make_wfg();
    ResourceManager* rm = make_rm(wfg);
    WorkloadGenerator* wg = make_wg(rm);

    assert(wg->rm == rm);
    assert(wg->adversarialMode == false);
    assert(wg->task_count == 0);
    assert(wg_destroy(wg) == 0);

    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] generator_init_destroy\n");
}

void test_fetch_thread_validation(void) {
    WaitForGraph* wfg = make_wfg();
    ResourceManager* rm = make_rm(wfg);
    WorkloadGenerator* wg = make_wg(rm);

    assert(wg_fetch_next(wg, -2) == NULL);
    assert(wg_fetch_next(wg, MAX_THREADS) == NULL);
    //empty queue delivers nothing, no matter who asks
    assert(wg_fetch_next(wg, 0) == NULL);
    assert(wg_fetch_next(wg, -1) == NULL);

    assert(wg_destroy(wg) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] fetch_thread_validation\n");
}

void test_scenario_task_counts(void) {
    WaitForGraph* wfg = make_wfg();
    ResourceManager* rm = make_rm(wfg);
    WorkloadGenerator* wg = make_wg(rm);

    assert(wg_generate_deadlock(wg) == 0);
    assert(wg->task_count == WG_ACTIVE_THREADS * WG_CYCLES);

    assert(wg_generate_livelock(wg) == 0);
    assert(wg->task_count == WG_ACTIVE_THREADS * WG_CYCLES);

    assert(wg_generate_starvation(wg) == 0);
    assert(wg->task_count == WG_ACTIVE_THREADS * WG_CYCLES);

    assert(wg_generate_low_traffic(wg) == 0);
    assert(wg->task_count == WG_ACTIVE_THREADS);

    assert(wg_generate_high_traffic(wg) == 0);
    assert(wg->task_count == WG_ACTIVE_THREADS * WG_CYCLES);

    //adversarial mode doubles the cycle driven scenarios
    wg->adversarialMode = true;
    assert(wg_generate_deadlock(wg) == 0);
    assert(wg->task_count == WG_ACTIVE_THREADS * WG_CYCLES * 2);

    assert(wg_destroy(wg) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] scenario_task_counts\n");
}

void test_deadlock_task_shape(void) {
    WaitForGraph* wfg = make_wfg();
    ResourceManager* rm = make_rm(wfg);
    WorkloadGenerator* wg = make_wg(rm);
    WorkloadTask* task;

    assert(wg_generate_deadlock(wg) == 0);

    for (int t = 0; t < WG_ACTIVE_THREADS; t++) {
        int next = (t + 1) % WG_ACTIVE_THREADS;
        int drained = 0;

        while ((task = wg_fetch_next(wg, t)) != NULL) {
            assert(task->thread_id == t);
            assert(task->op_count == 6);

            //hold own resource, then request the next one: the cycle closes
            assert(task->ops[0].type == OP_ACQUIRE && task->ops[0].resource_id == t);
            assert(task->ops[1].type == OP_WORK && task->ops[1].resource_id == t);
            assert(task->ops[1].work_units == WG_WORK_HEAVY);
            assert(task->ops[2].type == OP_ACQUIRE && task->ops[2].resource_id == next);
            assert(task->ops[3].type == OP_WORK && task->ops[3].resource_id == next);
            assert(task->ops[3].work_units == WG_WORK_HEAVY);
            assert(task->ops[4].type == OP_RELEASE && task->ops[4].resource_id == next);
            assert(task->ops[5].type == OP_RELEASE && task->ops[5].resource_id == t);

            drained++;
        }
        assert(drained == WG_CYCLES);
    }

    assert(wg_destroy(wg) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] deadlock_task_shape\n");
}

void test_livelock_task_shape(void) {
    WaitForGraph* wfg = make_wfg();
    ResourceManager* rm = make_rm(wfg);
    WorkloadGenerator* wg = make_wg(rm);
    WorkloadTask* task;

    assert(wg_generate_livelock(wg) == 0);

    for (int t = 0; t < WG_ACTIVE_THREADS; t++) {
        int drained = 0;

        while ((task = wg_fetch_next(wg, t)) != NULL) {
            assert(task->thread_id == t);
            assert(task->op_count == 3);

            //rapid take, almost no work, hand back: churn without progress
            assert(task->ops[0].type == OP_ACQUIRE && task->ops[0].resource_id == WG_SHARED_RESOURCE);
            assert(task->ops[1].type == OP_WORK && task->ops[1].work_units == WG_WORK_LIGHT);
            assert(task->ops[2].type == OP_RELEASE && task->ops[2].resource_id == WG_SHARED_RESOURCE);

            drained++;
        }
        assert(drained == WG_CYCLES);
    }

    assert(wg_destroy(wg) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] livelock_task_shape\n");
}

void test_starvation_priority_split(void) {
    WaitForGraph* wfg = make_wfg();
    ResourceManager* rm = make_rm(wfg);
    WorkloadGenerator* wg = make_wg(rm);

    assert(wg_generate_starvation(wg) == 0);

    //worker 0 is the long holding rival, the rest fight for scraps
    for (int t = 0; t < WG_ACTIVE_THREADS; t++) {
        WorkloadTask* task = wg_fetch_next(wg, t);
        assert(task != NULL);
        assert(task->thread_id == t);

        int expected_units = (t == 0) ? WG_WORK_HEAVY : WG_WORK_LIGHT;
        assert(task->ops[0].type == OP_ACQUIRE && task->ops[0].resource_id == WG_SHARED_RESOURCE);
        assert(task->ops[1].type == OP_WORK && task->ops[1].work_units == expected_units);
        assert(task->ops[2].type == OP_RELEASE && task->ops[2].resource_id == WG_SHARED_RESOURCE);
    }

    assert(wg_destroy(wg) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] starvation_priority_split\n");
}

void test_low_traffic_no_contention(void) {
    WaitForGraph* wfg = make_wfg();
    ResourceManager* rm = make_rm(wfg);
    WorkloadGenerator* wg = make_wg(rm);
    WorkloadTask* task;

    assert(wg_generate_low_traffic(wg) == 0);

    int drained = 0;
    int seen_resources[1] = { 0 }; //bitmask over ids
    while ((task = wg_fetch_next(wg, 0)) != NULL) {
        assert(task->thread_id == -1);
        assert(task->op_count == 3);

        int resource = task->ops[0].resource_id;
        assert(resource >= WG_LOW_RESOURCE_BASE);
        assert(resource < WG_LOW_RESOURCE_BASE + WG_ACTIVE_THREADS);
        //no resource is ever shared between two tasks here
        assert((seen_resources[0] & (1 << resource)) == 0);
        seen_resources[0] |= (1 << resource);

        assert(task->ops[1].type == OP_WORK && task->ops[1].work_units == WG_WORK_HEAVY);
        assert(task->ops[2].type == OP_RELEASE && task->ops[2].resource_id == resource);

        drained++;
    }
    assert(drained == WG_ACTIVE_THREADS);

    assert(wg_destroy(wg) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] low_traffic_no_contention\n");
}

void test_high_traffic_shared_resource(void) {
    WaitForGraph* wfg = make_wfg();
    ResourceManager* rm = make_rm(wfg);
    WorkloadGenerator* wg = make_wg(rm);
    WorkloadTask* task;

    assert(wg_generate_high_traffic(wg) == 0);

    int drained = 0;
    while ((task = wg_fetch_next(wg, 0)) != NULL) {
        assert(task->thread_id == -1);
        assert(task->op_count == 3);

        //every task fights over the same single resource
        assert(task->ops[0].type == OP_ACQUIRE && task->ops[0].resource_id == WG_SHARED_RESOURCE);
        assert(task->ops[1].type == OP_WORK && task->ops[1].resource_id == WG_SHARED_RESOURCE);
        assert(task->ops[1].work_units == WG_WORK_LIGHT);
        assert(task->ops[2].type == OP_RELEASE && task->ops[2].resource_id == WG_SHARED_RESOURCE);

        drained++;
    }
    assert(drained == WG_ACTIVE_THREADS * WG_CYCLES);

    assert(wg_destroy(wg) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] high_traffic_shared_resource\n");
}

void test_fetch_marks_consumed_once(void) {
    WaitForGraph* wfg = make_wfg();
    ResourceManager* rm = make_rm(wfg);
    WorkloadGenerator* wg = make_wg(rm);
    WorkloadTask* first;
    WorkloadTask* second;

    assert(wg_generate_low_traffic(wg) == 0);

    first = wg_fetch_next(wg, 0);
    assert(first != NULL);
    assert(first->consumed == true);

    //same task never comes back, the next one does
    second = wg_fetch_next(wg, 0);
    assert(second != NULL);
    assert(second != first);

    assert(wg_destroy(wg) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] fetch_marks_consumed_once\n");
}

void test_worker_null_api(void) {
    assert(worker_start(NULL) == EINVAL);
    assert(worker_run(NULL) == EINVAL);
    assert(worker_stop(NULL) == EINVAL);
    assert(worker_destroy(NULL) == EINVAL);

    printf("[PASS] worker_null_api\n");
}

void test_worker_init_validation(void) {
    WaitForGraph* wfg = make_wfg();
    ResourceManager* rm = make_rm(wfg);
    WorkloadGenerator* wg = make_wg(rm);
    Worker worker;

    assert(worker_init(NULL, 0, wg) == EINVAL);
    assert(worker_init(&worker, 0, NULL) == EINVAL);
    assert(worker_init(&worker, -1, wg) == EINVAL);
    assert(worker_init(&worker, MAX_THREADS, wg) == EINVAL);

    assert(worker_init(&worker, 3, wg) == 0);
    assert(worker.thread_id == 3);
    assert(worker.generator == wg);
    assert(worker.retry == 0);
    assert(worker.yield == 0);
    assert(worker.has_made_progress == false);
    assert(worker.started == false);
    assert(worker.running == false);

    assert(wg_destroy(wg) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] worker_init_validation\n");
}

void test_worker_run_without_scenario(void) {
    WaitForGraph* wfg = make_wfg();
    ResourceManager* rm = make_rm(wfg);
    WorkloadGenerator* wg = make_wg(rm);
    Worker worker;

    assert(worker_init(&worker, 0, wg) == 0);

    //not running yet, the loop body must stay untouched
    assert(worker_run(&worker) == 0);
    assert(worker.has_made_progress == false);

    //running with an empty generator queue: immediate clean exit
    worker.running = true;
    assert(worker_run(&worker) == 0);
    assert(worker.has_made_progress == false);

    assert(wg_destroy(wg) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] worker_run_without_scenario\n");
}

void test_worker_executes_task_ops(void) {
    WaitForGraph* wfg = make_wfg();
    ResourceManager* rm = make_rm(wfg);
    WorkloadGenerator* wg = make_wg(rm);
    Worker worker;

    assert(wg_generate_low_traffic(wg) == 0);
    assert(worker_init(&worker, 0, wg) == 0);

    //direct single-thread run, no start needed
    worker.running = true;
    assert(worker_run(&worker) == 0);

    //dummy manager serves every acquire, so the tasks land as progress
    assert(worker.has_made_progress == true);
    assert(worker.retry == 0);
    assert(worker.yield == 0);

    //the whole queue got consumed
    for (int i = 0; i < wg->task_count; i++) {
        assert(wg->tasks[i].consumed == true);
    }

    assert(wg_destroy(wg) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] worker_executes_task_ops\n");
}

void test_worker_targets_only_own_tasks(void) {
    WaitForGraph* wfg = make_wfg();
    ResourceManager* rm = make_rm(wfg);
    WorkloadGenerator* wg = make_wg(rm);
    Worker worker;

    assert(wg_generate_deadlock(wg) == 0);
    assert(worker_init(&worker, 1, wg) == 0);

    worker.running = true;
    assert(worker_run(&worker) == 0);
    assert(worker.has_made_progress == true);

    //tasks of the other workers remain untouched in the queue
    int others_left = 0;
    for (int i = 0; i < wg->task_count; i++) {
        if (wg->tasks[i].consumed) {
            assert(wg->tasks[i].thread_id == 1);
        } else {
            assert(wg->tasks[i].thread_id != 1);
            others_left++;
        }
    }
    assert(others_left == (WG_ACTIVE_THREADS - 1) * WG_CYCLES);

    assert(wg_destroy(wg) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] worker_targets_only_own_tasks\n");
}

void test_worker_thread_lifecycle(void) {
    WaitForGraph* wfg = make_wfg();
    ResourceManager* rm = make_rm(wfg);
    WorkloadGenerator* wg = make_wg(rm);
    Worker worker;

    assert(wg_generate_low_traffic(wg) == 0);
    assert(worker_init(&worker, 2, wg) == 0);

    assert(worker_start(&worker) == 0);
    assert(worker.started == true);
    assert(worker.running == true);

    //starting an already running worker is a clean no-op
    assert(worker_start(&worker) == 0);

    assert(worker_stop(&worker) == 0);
    assert(worker.running == false);

    assert(worker_destroy(&worker) == 0);
    assert(worker.started == false);

    //destroy on a joined worker does nothing harmful
    assert(worker_destroy(&worker) == 0);

    assert(wg_destroy(wg) == 0);
    assert(rm_destroy(rm) == 0);
    assert(wfg_destroy(wfg) == 0);
    printf("[PASS] worker_thread_lifecycle\n");
}

int main(void) {
    test_generator_null_input();
    test_generator_init_destroy();
    test_fetch_thread_validation();
    test_scenario_task_counts();
    test_deadlock_task_shape();
    test_livelock_task_shape();
    test_starvation_priority_split();
    test_low_traffic_no_contention();
    test_high_traffic_shared_resource();
    test_fetch_marks_consumed_once();

    test_worker_null_api();
    test_worker_init_validation();
    test_worker_run_without_scenario();
    test_worker_executes_task_ops();
    test_worker_targets_only_own_tasks();
    test_worker_thread_lifecycle();

    printf("=========================\n");
    printf("All tests passed successfully!\n");

    return 0;
}
