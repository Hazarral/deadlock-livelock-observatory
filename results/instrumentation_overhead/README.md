# Instrumentation overhead

Checklist #17, section 5 "Instrumentation overhead". Method from issue #23, section 2.2.

## What is compared

The same scenario runs under three configurations:

| Configuration | Detector | Logging (JSONL file) | Wait-for graph and counters |
|---|---|---|---|
| baseline | off | off | on |
| detection | on | off | on |
| full | on | on | on |

```text
Runtime overhead (%) = (T_instrumented - T_baseline) / T_baseline * 100
```

`T` is the median of `work_us`: the time from the start of the run until the last thread finished,
measured with `CLOCK_MONOTONIC` in microseconds. It is not rounded to the detector's 10 ms polling
interval (the runner's `elapsed_ms` is). Parsing the scenario file is not included.

The three configurations take turns run by run (baseline, detection, full, baseline, ...), so a slow
moment of the machine affects all of them alike. Only runs that ended as `completed` are counted.

**Not measured:** the wait-for graph and the counters cannot be switched off without changing how
resources are allocated, so they are part of every configuration, including the baseline. Their
cost is not in these numbers.

## Results

Machine: 2 CPU cores (Intel Xeon 2.1 GHz), Linux 6.18, GCC 13.3, default runner options.

| Scenario | Runs per config | Baseline median | Detection | Full (detector + logging) |
|---|---|---|---|---|
| `blocking_benchmark.dlo` (lock-heavy) | 200 | 1.15 ms | 1.22 ms (+6.1%) | 30.2 ms (+2525%) |
| `contention.dlo` (convoy, mostly `work`) | 10 | 2351 ms | 2353 ms (+0.1%) | 2352 ms (+0.0%) |

Raw data: `blocking_benchmark_200runs.csv` and `contention_10runs.csv` (one line per run, summary at the end).

## Findings

1. **Logging is by far the most expensive part.** On the lock-heavy benchmark, turning on the JSONL
   log makes the workload about 26 times slower, writing about 5,000 lines per run. Every log line
   takes one global mutex and calls `fflush`, so all 32 threads queue behind the log and each line
   becomes a system call.
2. **The detector itself is cheap.** It costs about 4 to 6% on the lock-heavy benchmark (three
   repetitions of 200 runs gave +6.2%, +4.1% and +6.1%). With 30 runs the difference is inside the
   noise and can even come out negative, so it needs many runs to see.
3. **On a realistic scenario the overhead disappears.** `contention.dlo` spends nearly all its time
   in `work` (sleeping), so neither the detector nor logging changes its run time measurably (within 0.1%).

## Limitations

- One machine, 2 cores. Thread scheduling, and so the numbers, will differ on other machines.
- The lock-heavy benchmark is artificial on purpose: it is almost only locking, so it shows the
  worst case. Real scenarios with `work` are closer to the `contention.dlo` result.
- Logging slows threads down, which also changes their timing. Issue #23 notes this can change
  verdicts (for example livelock versus error), so logging is not a neutral observer.
- Console logging (`mirror_console`) was not measured separately.

## How to reproduce

```bash
cmake -S . -B build && cmake --build build
./build/overhead_experiment scenarios/blocking_benchmark.dlo 200 /tmp/overhead_log.jsonl
./build/overhead_experiment scenarios/contention.dlo 10 /tmp/overhead_log.jsonl
```

Arguments: scenario file, runs per configuration (default 10), and where to write the log of the
`full` configuration (default `overhead_log.jsonl`). Use a scenario that always completes: with the
detector off, a deadlock would only end at the 3 s timeout.
