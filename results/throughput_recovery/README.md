# Throughput loss and recovery cost

Evaluation of delivered-work throughput, lost work, detection latency and victim-cancellation
recovery cost on the circular 4-thread workload.

## What is measured

All runs use the same 4 threads, 4 resources and **65 `work` units** (one `work 1` unit is the
nominal 1 ms sleep in `src/worker.c`). The workload files are:

| Config | Scenario | Recovery | Description |
|---|---|---|---|
| `ideal_parallel` | `scenarios/parallel_baseline_blocking.dlo` | n/a | Same 65 work units, same thread/resource count, each thread uses its own resource: contention-free upper bound (no deadlock possible) |
| `deadlock_recovered` | `scenarios/circular_blocking.dlo` | on | Three-thread circular deadlock on blocking policy; detector confirms it, cancels one victim, remaining threads finish |
| `deadlock_no_recovery` | `scenarios/circular_blocking.dlo` | off | Same deadlock without recovery; measured separately (5 runs) |
| `avoidance` | `scenarios/circular_avoidance.dlo` | off | Banker avoidance on the same circular resource pattern |
| `prevention` | `scenarios/circular_prevention.dlo` | off | Hold-and-wait prevention on the same workload |
| `ordered` | `scenarios/circular_ordered.dlo` | off | Ordered acquisition on the same workload |

`circular_blocking.dlo` has `T1`/`T2`/`T3` each doing 20 work units and `T4` doing 5, total `W = 65`.
The fault-free baseline performs the same 65 work units without contention.

## Instrumentation added for this experiment

Previously `RunnerResult` had timing fields (`work_us`, `recovery_us`, `detection_latency_ms`)
but no notion of how much work was actually completed. Added:

- `Worker`: `work_units_done` (each completed `work 1` unit), `ops_done`, `tasks_completed`.
- `RunnerResult`: `work_units_total`, `work_units_done`, `tasks_completed`, `worker_count`.
- `tools/recovery_experiment.c` (target `recovery_experiment`): runs configs round-robin,
  outputs one CSV row per run plus summary lines beginning with `#`.

## Definitions and formulas

- **Completion ratio** = `work_done / work_total` (65).
- **Work lost** = `work_total - work_done` (the cancelled victim's remaining work, or work never
  reached after an error/starvation/livelock outcome).
- **Throughput** = `work_done / (work_us / 1e6)` in completed work units per second.
  `work_us` is the exact monotonic time from worker start to the last worker finishing; it is
  `-1` when not every worker finished (deadlock/starvation/error outcomes).
- **Throughput loss** = `(1 - median_throughput_config / median_throughput_ideal) * 100`.
  Positive means less delivered work per second than the ideal parallel baseline.
- **Recovery cost** = `recovery_us`: total time per run from `rm_cancel()` until the victim worker
  has noticed cancellation, released its resources and ended. It excludes detection time and is
  only counted for runs with a victim.
- **Detection latency** = `detection_latency_ms`: from the first thread starting to wait (last link
  of the cycle) to deadlock confirmation. Total reaction time is approximately
  `detection_latency_ms + recovery_us`.

Reproduce the metrics with the raw CSV columns:
`work_done`, `work_total`, `completion_ratio`, `throughput`, `detection_latency_ms`, `recovery_us`,
`victims`, `work_lost = work_total - work_done`.

## Method

- 20 repetitions per config in `throughput_recovery_20runs.csv`, configs interleaved run by run
  (ideal, recovered, avoidance, prevention, ordered) so machine drift affects them equally.
- `deadlock_no_recovery` was run separately in a fresh process for 5 repetitions
  (`deadlock_no_recovery_5runs.csv`) because an unrecovered deadlock leaves an engine with three
  blocked threads allocated per run.
- Runner defaults: `timeout_ms=3000`, `poll_interval_ms=10`, `livelock_retries=1000`;
  detector enabled for every config; logging disabled (`obs_log_enable(false)`), so JSONL/console
  instrumentation overhead is not included here (see `results/instrumentation_overhead/`).
- Only `work_us` (microseconds) is used for duration, not the poll-rounded `elapsed_ms`.
- Raw per-run rows are in the CSV files; the `#` lines at the bottom contain the summaries.
- Machine: Intel Core i5-12450H (8 cores / 12 logical), Linux 6.18.40.1-microsoft-standard-WSL2
  (Ubuntu on WSL2), GCC 15.2.0, CMake 4.2.3, commit `7f9c4a9` plus the work-accounting/experiment
  additions.

## Results

### `throughput_recovery_20runs.csv`

| Config | Runs | Outcome | Completion ratio | Work lost | Median `work_us` | Median throughput (units/s) | Throughput loss vs ideal | Median detection (ms) | Median recovery (µs) | Victims |
|---|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `ideal_parallel` | 20 | completed | 1.000 | 0 | 22,276 | 2918.0 | 0.0% | n/a | n/a | 0 |
| `deadlock_recovered` | 20 | recovered | 0.846 | 10 | 53,767 | 1022.9 | 64.9% | 19 | 1,103 | 20 (1/run) |
| `avoidance` | 20 | starvation* | 0.415 | 38 | n/a | n/a | n/a | 30 | n/a | 0 |
| `prevention` | 20 | error | 0.662 | 22 | n/a | n/a | n/a | n/a | n/a | 0 |
| `ordered` | 20 | error | 0.662 | 22 | n/a | n/a | n/a | n/a | n/a | 0 |

`unsettled` means `work_us == -1` because the run ended before all workers finished (deadlock,
starvation or error), so throughput is reported as `n/a`; completion ratio/elapsed time still use
the per-worker work counters.

\* `avoidance` was classified as `RUNNER_STARVATION` in this environment: the Banker retry loop
(EBUSY/EAGAIN retries) reaches the livelock/starvation retry threshold while denied threads wait
for a safe state, so the run is cut short after ~30 ms with only 26–27/65 work units done. This
is the known retry-vs-detector interaction, not a clean measurement of Banker throughput; fix
that interaction (or use a separate wait path) before quoting an avoidance overhead number.

### `deadlock_no_recovery_5runs.csv`

| Config | Runs | Outcome | Completion ratio | Work lost | Median detection (ms) | Median `elapsed_ms` | Abandoned |
|---|---:|---|---:|---:|---:|---:|---|
| `deadlock_no_recovery` | 5 | deadlock | 0.538 | 30 | 19 | 30 | true (all 5) |

Without recovery, `T1/T2/T3` stay blocked forever after deadlock and only `T4` completes
(5 work units) plus the first 10 work units already done by each blocked thread: 35/65 = 53.8%
delivered, 30 work units lost, `work_us = -1`.

## Findings

1. **Recovery restores most of the lost work.** Without recovery only 35/65 work units (53.8%) are
   delivered before the run is classified deadlocked. With victim cancellation 55/65 (84.6%) are
   delivered; the cancelled victim loses its remaining 10 work units (15.4% of the workload).
2. **Recovery cost is about 1.1 ms per victim plus detection time.** Median `recovery_us` is
   1,103 µs (~1.1 ms; range 1,041–2,202 µs over the 20 runs) for one victim per recovered run;
   median detection latency is 19 ms, so total reaction is roughly 20 ms. This is end-to-end
   cancellation latency: the victim notices cancellation at its next `RM_WAIT_SLICE_MS` (10 ms)
   wait-slice check and is then settled by the runner's 1 ms polling loop, not just the
   `rm_cancel()` call. The measured 1,041–2,202 µs range reflects where each confirmation landed
   relative to the victim's current wait slice.
3. **Throughput loss vs ideal parallel is 64.9%** (1022.9 vs 2918.0 work units/s; median makespan
   53.8 ms vs 22.3 ms). Part of this is the 15.4% lost work (victim cancellation), and the rest is
   serialization/recovery overhead relative to the contention-free upper bound.
4. **Prevention and ordered policies lose work by aborting at the failed acquire.** Both deliver
   43/65 work units (66.2%, 22 lost) because `T1/T2/T3` stop at their second acquire (EBUSY or
   EDEADLK) after their first 10 work units, with some second `work` partially run before the
   error ends the run. Their `work_us` is `n/a` because the error outcome stops the run before all
   workers finish (`unsettled`), and their `elapsed_ms` median is ~20 ms.

## Limitations

- One machine: WSL2 Ubuntu on Windows 10 host (Intel i5-12450H, 8 cores / 12 logical threads),
  Linux 6.18.40.1-microsoft-standard-WSL2, GCC 15.2.0. Absolute timings depend on the VM,
  scheduling and timer resolution; re-run the documented commands on the target VM for its numbers.
- `ideal_parallel` is a contention-free upper bound with disjoint resources, not a realistic
  workload; it isolates lost work/recovery cost rather than modeling a real application.
- 20 runs per config; report medians and raw rows. Scheduling noise is visible in the CSVs.
- `avoidance` did not complete on this host (misclassified as starvation as noted);
  prevention/ordered error outcomes leave `work_us = -1`.
- No-recovery runs leave stuck threads/engines allocated by design; only 5 runs were done in a
  separate process.
- Work units count `work` sleeps only; acquire/release instructions are not weighted. The ideal
  baseline has the same number of acquire/release instructions (6, 6, 6, 3) as the circular
  scenario, so lock-op count is balanced.

## How to reproduce

```bash
cmake -S . -B build
cmake --build build --target recovery_experiment
mkdir -p results/throughput_recovery
./build/recovery_experiment 20 \
  ideal_parallel=scenarios/parallel_baseline_blocking.dlo \
  deadlock_recovered=scenarios/circular_blocking.dlo@recover \
  avoidance=scenarios/circular_avoidance.dlo \
  prevention=scenarios/circular_prevention.dlo \
  ordered=scenarios/circular_ordered.dlo \
  > results/throughput_recovery/throughput_recovery_20runs.csv
./build/recovery_experiment 5 \
  deadlock_no_recovery=scenarios/circular_blocking.dlo \
  > results/throughput_recovery/deadlock_no_recovery_5runs.csv
```

The experiment uses only `project_core` and does not require logging to be enabled.

Raw data:

- `throughput_recovery_20runs.csv`
- `deadlock_no_recovery_5runs.csv`
