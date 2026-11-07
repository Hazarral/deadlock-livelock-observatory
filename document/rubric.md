## Grading Rubric

| Criterion | Weight | What is assessed | Hard failure examples |
| --- | --- | --- | --- |
| System design and OS reasoning | 20% | Architecture, invariants, interfaces, resource model, and correct mapping from course concepts to implementation. | Cannot state the invariant or explain the OS mechanism used. |
| Implementation correctness | 20% | Core functionality, concurrency correctness, error handling, bounded cleanup, and automated tests. | Only the demo path works; race/failure cases are ignored. |
| Fault/adversarial evaluation | 15% | Quality and reproducibility of stress workloads, crash/fault injection, edge cases, and negative tests. | No reproducible failing baseline, or tests are unbounded. |
| Observability and evidence | 15% | Structured traces, counters, logs, state snapshots, and ability to explain a failure from evidence. | Claims rely only on screenshots or prose without raw evidence. |
| Performance and overhead | 10% | Appropriate metrics, repeated experiments, comparison methodology, and recognition of measurement limitations. | Single run, incomparable configurations, or no measurement method. |
| Safety and isolation discipline | 10% | Isolation, resource caps, scope control, non-destructive defaults, and recovery plan. | Touches non-lab data/hosts or lacks caps/cleanup. |
| Reproducibility and oral defense | 10% | Clean setup, documented commands, artifact completeness, and demonstrated individual understanding. | Cannot rebuild from clean VM or cannot explain own implementation. |

### Minimum final submission package:

* Source code and build/run instructions;
* automated functional tests plus bounded failure/adversarial tests;
* raw measurements/traces and experiment scripts;
* a concise technical report covering architecture, invariants, experiments, limitations, and course-outline mapping;
* and a clean-VM reproduction demonstration with individual oral defense.

## Adversarial Deadlock and Livelock Observatory

**Primary course-outline area.** Processes and process management.

**Core OS domains.** mutexes, semaphores, condition variables, deadlock, livelock, lock ordering, detection.

**Project brief.** Build a multithreaded resource manager plus a workload generator that intentionally drives it toward deadlock, livelock, starvation, and convoy behavior. The main deliverable is an observability and diagnosis subsystem that can distinguish these failure modes from ordinary slow execution and identify the dependency cycle or liveness failure responsible.

### Required technical work

* Implement at least three resource-allocation policies, including one susceptible to deadlock and one prevention or avoidance strategy.

* Construct a runtime wait-for graph from instrumented lock/resource events and detect cycles without stopping the process for long periods.

* Create separate reproducible scenarios for deadlock, livelock, starvation, and heavy contention; the detector must classify them using measurable criteria.

* Compare recovery options such as victim cancellation, lock-order enforcement, timeout-based rollback, or resource preemption where applicable.

* Quantify detection latency, instrumentation overhead, throughput loss, and recovery cost.

**Stretch goal.** Integrate Linux tracing data or lock diagnostics to compare the project detector with operating-system-provided evidence.

### Minimum acceptance gate

* A clean-machine or clean-VM reproduction script/setup guide works without undocumented manual fixes.

* The team demonstrates at least one controlled baseline failure and shows, with traces or state evidence, why it occurs.

* The final design is evaluated quantitatively and includes at least one negative/edge-case test intended to disprove the team's own assumptions.

* Every team member can explain the relevant kernel/user boundary, resource-management mechanism, and failure or protection invariant during the oral defense.