# Recovery options

Compares ways out of a deadlock: what each one costs in lost work and time. All scenarios are the
committed files in `scenarios/`, each run with the policy it declares, at commit `0e66eac`.
Delivered work units and throughput on the circular workload are measured separately in
`../throughput_recovery/`.

## What is compared

`../../tools/recovery_options_experiment.c` runs every scenario file as written. For a file with the `blocking`
policy there are three cases, for any other policy two:

| Case | Meaning |
|---|---|
| `no_recovery` | Control: the detector reports a deadlock, nothing is done |
| `cancel_victim` | The detector finds the cycle, the RecoveryEngine cancels one thread |
| `cancel_victim_runner` | The same through `runner_run`, to cross-check the harness |
| `policy_only` | The policy alone, no detector |
| `policy_runner` | The same file through `runner_run`, to see how the detector classifies it |

Only cancelling a victim is recovery in the strict sense. The other policies stop the deadlock from
forming or from lasting.

The harness has its own poll loop over the engine parts, because `runner_run` reports `error` as soon
as any worker aborts and stops the others, so it cannot say how much work survives. It polls every
10 ms and confirms a cycle on 2 polls, like the runner. The cases take turns run by run.

Machine: WSL2 Ubuntu 26.04.1 LTS (Linux 6.18.40.1-microsoft-standard-WSL2), 12 logical CPUs,
GCC 15.2.0, Debug build. Times are medians.

## Results: circular dependency

100 runs per case, deadline 1000 ms.

| Scenario | How the deadlock is handled | Threads finished (of 4) | Aborted | Time until nothing is running | `runner_run` says |
|---|---|---|---|---|---|
| `circular_blocking` | nothing | 1 | none, 3 stuck | never | - |
| `circular_blocking` | cancel victim | 3 | T3 | 54.1 ms | recovered (100 of 100) |
| `circular_ordered` | lock order enforced | 3 | T3 | 33.8 ms | error |
| `circular_nonblocking` | fail at once | 2 | 2 of T1, T2, T3 | 22.4 ms | error |
| `circular_prevention` | no hold-and-wait | 2 | 2 of T1, T2, T3 | 22.5 ms | error |
| `circular_avoidance` | banker's algorithm | 4 | none | 73.2 ms | starvation |
| `circular_bounded_retry` (*) | retry, then give up | 2 | 2 of T1, T2, T3 | 145.4 ms | livelock |

(*) Not comparable with the rows above: its threads ask for more resources (T1 and T2 take three).

Detection latency for `cancel_victim` is 19 ms, and the victim lets go about 1.1 ms after the cancel
(median `recovery_us` 1,113 µs; `cancel_victim_runner` 1,106 µs).

Raw data: `circular_100runs.csv` (one line per run and case).

## Results: scenarios without a deadlock

The other 16 files, 20 runs per case, deadline 5000 ms.

- **No thread was ever cancelled.** Every `blocking` file finished all its threads with recovery on.
- **Lock order enforced, `backward_acquisition_ordered`:** both threads are aborted (0 of 2 finish)
  in about 0.1 ms. The `blocking` version of the same file finishes 2 of 2 in about 5.6 ms and cannot
  deadlock.
- **Retry then give up, `convoy_bounded_retry`:** 1 of 4 finishes. The `blocking` version finishes 4
  of 4 in the same 2.3 s.
- **Normal execution:** blocking, bounded-retry, nonblocking, ordered and prevention finish 3 of 3 in
  about 15 ms. `normal_execution_avoidance` (policy only) also finishes 3 of 3 but takes 37.7 ms and
  about 3,200 retries; through `runner_run` it was classified `completed` 12 of 20 runs and
  `starvation` 8 of 20.
- **Starvation scenario:** `starvation_bounded_retry` (policy only) finishes 4 of 4 in 85.0 ms with
  about 12,500 retries; through `runner_run` it is classified `starvation` in all 20 runs.

Raw data: `other_scenarios_20runs.csv`.

## Findings

1. **Cancelling a victim loses one task.** It is always T3: all three hold one resource, and the tie
   goes to the one declared last.
2. **Lock order enforcement loses the same task about 20 ms sooner,** because there is nothing to
   detect. It also refuses work that could never deadlock (`backward_acquisition_ordered`).
3. **Failing at once loses two tasks,** and is the quickest.
4. **Avoidance loses nothing but is the slowest** on the same workload (median about 10,100 retries,
   73.2 ms). `banker_max_claim` always returns `true`, so every thread is assumed to need every
   resource. The retry-heavy wait is also classified as `starvation` by `runner_run` even though all
   4 threads finish when left to run.
5. **Cancelling a victim can fail** when the wall clock steps backwards, see below.

## Recovery failure when the wall clock steps

`lock_timed` (`src/resource.c`) gives `pthread_mutex_timedlock` a deadline on `CLOCK_REALTIME`. If the
wall clock is set back, the 10 ms wait slice lasts that much longer. The victim then does not notice
the cancel within the runner's 200 ms window, and the run ends as `deadlock` with its threads stuck.

On this machine the clock stepped back by 0.6 to 0.8 s about every 500 runs. In 7000 runs of
`circular_blocking` with recovery on (at commit `7f9c4a9`; `src/resource.c` has not changed since),
all 4 failures fell in a run with such a step. The 100 runs in the table above all recovered, which
is too few to rule the failure out. A fix has not been written or tested; waiting on
`CLOCK_MONOTONIC` (`pthread_mutex_clocklock` on Linux) is the likely one, and MinGW would need its
own solution.

## Differences from the scenario expectation notes

- `circular_avoidance.dlo` expects `completed`. That is what the program reports without `-d`; with
  the detector on (`-d`) it reports `starvation`, although all 4 threads finish if left to run.
- `normal_execution_avoidance.dlo` finishes 3 of 3, but the retry-heavy wait is classified `starvation` in 8 of 20 runs
  through `runner_run`.

## Limitations

- One machine (WSL2 Ubuntu 26.04.1 LTS, 12 logical CPUs, GCC 15.2.0). The deadlock scenarios use
  fixed 10 ms `work` steps.
- The retry budget of `bounded_retry` is a compile-time constant (10,000), so it was not varied.
- No committed scenario runs `bounded_retry` on the same workload as the other circular files.
- An aborted thread is not restarted, so its work is lost.
- The main program never turns recovery on (`src/loader.c` uses the default options).

## How to reproduce

```bash
cmake -S . -B ~/dlo-build -DCMAKE_BUILD_TYPE=Debug
cmake --build ~/dlo-build --target recovery_options_experiment
~/dlo-build/recovery_options_experiment 100 1000 scenarios/circular_*.dlo > circular.csv
~/dlo-build/recovery_options_experiment 20 5000 $(ls scenarios/*.dlo | grep -v /circular_) > others.csv
```

Run it on Linux or WSL. It also builds with MinGW on Windows, but the timing columns are wrong there:
microsecond times are held in a `long`, which is 32 bits on Windows.

Arguments: runs per case, deadline in ms, then the scenario files. CSV rows go to standard output,
a summary to standard error. `-1` means there is no value.

In a working folder with scenario files of your own, the second command picks them up too. Use
`git ls-files scenarios` to run only the committed ones.
