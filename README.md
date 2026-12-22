# deadlock-livelock-observatory
An OS project about Adversarial Deadlock and Livelock Observatory, making a multithreaded resource manager with a workload generator with reproducible race conditions.

## Prerequisites
- Linux environment with POSIX thread (pthread) support.
  - Ubuntu 24.04 LTS is recommended.
- C compiler with C23 support:
  - GCC 13 or newer, or
  - Clang 19 or newer.
- CMake 3.21 or newer.
- Make or Ninja.
- Git (for cloning the repository).

## Getting Started

The following instructions assume a fresh Ubuntu 24.04 LTS
installation with internet access and sudo privileges.

The observatory uses DLO 1.0 (informal versioning), a custom domain-specific language for describing concurrent workloads, resource dependencies, and allocation policies. The language interpreter is integrated into the observatory and requires no separate installation. Its source files start with `dlo_` prefix.

### 1. Install dependencies

```bash
sudo apt update
sudo apt install -y build-essential cmake git
```

### 2. Verify the toolchain

```bash
gcc --version
cmake --version
```

Ensure that GCC is version 13 or newer and that CMake
satisfies the minimum version specified in the prerequisites.

### 3. Clone the repository

```bash
git clone https://github.com/Hazarral/deadlock-livelock-observatory.git
cd deadlock-livelock-observatory
```

### 4. Configure and build

From the repository root, execute:

```bash
cmake -S . -B build
cmake --build build
```

All compiled binaries will be generated in the `build/` directory.

### 5. Run tests (optional)

```bash
ctest --test-dir build --output-on-failure
```

### 6. Run the observatory

```bash
./build/deadlock_livelock_observatory -ld
```

Details of the flags can be found in the **Usage** section below.

When prompted for a scenario file, enter a file path, for example:

```text
scenarios/circular_blocking.dlo
```

Predefined scenarios are available in the `scenarios/` directory.

## Usage

The observatory supports the following command-line flags:

| Flag | Description |
|---|---|
| `-l` | Enable logging |
| `-d` | Enable concurrency anomaly detection |
| `-ld` | Enable both |

Without detection enabled, execution continues until completion,
worker failure, or timeout.

When prompted, enter the path to a `.dlo` scenario file.
Both absolute and relative paths are supported.

Users can write and execute their own `.dlo` scenarios
without modifying or recompiling the observatory.

Enter `q` to exit the observatory.

<details>
<summary>Example livelock execution</summary>
  
```
hazarral@hazarral-VMware-Virtual-Platform:~/deadlock-livelock-observatory$ ./build/deadlock_livelock_observatory -ld
Welcome to Deadlock-Livelock Observatory :3
Enter the .dlo file path (or 'q' to exit): scenarios/circular_bounded_retry.dlo
20596.939 [ACQUIRE ] T1 acquired R1
20597.095 [ACQUIRE ] T0 acquired R0
20597.376 [ACQUIRE ] T3 acquired R3
20597.440 [ACQUIRE ] T2 acquired R2
20603.049 [RELEASE ] T3 released R3
20608.859 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=1 yield=1)
20608.908 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=100 yield=100)
20608.924 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=1 yield=1)
20608.939 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=100 yield=100)
20608.952 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=1 yield=1)
20608.969 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=100 yield=100)
20609.995 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=200 yield=200)
20610.042 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=200 yield=200)
20610.096 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=200 yield=200)
20611.141 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=300 yield=300)
20611.255 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=300 yield=300)
20611.292 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=300 yield=300)
20612.278 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=400 yield=400)
20612.393 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=400 yield=400)
20612.459 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=400 yield=400)
20613.445 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=500 yield=500)
20613.548 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=500 yield=500)
20613.615 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=500 yield=500)
20614.851 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=600 yield=600)
20614.886 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=600 yield=600)
20614.899 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=600 yield=600)
20615.946 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=700 yield=700)
20615.975 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=700 yield=700)
20615.987 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=700 yield=700)
20618.307 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=800 yield=800)
20618.527 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=800 yield=800)
20618.625 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=800 yield=800)
20619.584 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=900 yield=900)
20619.680 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=900 yield=900)
20619.714 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=900 yield=900)
20620.674 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=1000 yield=1000)
20620.780 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=1000 yield=1000)
20621.206 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=1000 yield=1000)
20621.775 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=1100 yield=1100)
20621.876 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=1100 yield=1100)
20622.292 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=1100 yield=1100)
20622.912 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=1200 yield=1200)
20623.031 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=1200 yield=1200)
20623.407 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=1200 yield=1200)
20624.511 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=1300 yield=1300)
20624.554 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=1300 yield=1300)
20624.804 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=1300 yield=1300)
20626.104 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=1400 yield=1400)
20626.132 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=1400 yield=1400)
20626.144 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=1400 yield=1400)
20627.191 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=1500 yield=1500)
20627.620 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=1500 yield=1500)
20627.953 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=1500 yield=1500)
20628.284 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=1600 yield=1600)
20628.711 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=1600 yield=1600)
20629.037 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=1600 yield=1600)
20629.368 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=1700 yield=1700)
20629.803 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=1700 yield=1700)
20630.166 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=1700 yield=1700)
20630.510 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=1800 yield=1800)
20630.914 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=1800 yield=1800)
20631.261 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=1800 yield=1800)
20631.586 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=1900 yield=1900)
20632.154 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=1900 yield=1900)
20633.634 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=1900 yield=1900)
20633.647 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=2000 yield=2000)
20634.698 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=2100 yield=2100)
20634.725 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=2000 yield=2000)
20634.738 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=2000 yield=2000)
20635.784 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=2100 yield=2100)
20635.811 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=2200 yield=2200)
20635.823 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=2100 yield=2100)
20636.870 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=2200 yield=2200)
20636.897 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=2300 yield=2300)
20636.910 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=2200 yield=2200)
20637.957 [WORKER  ] T0 retrying to acquire R1 (err=16 retry=2300 yield=2300)
20637.986 [WORKER  ] T2 retrying to acquire R0 (err=16 retry=2400 yield=2400)
20638.457 [WORKER  ] T1 retrying to acquire R2 (err=16 retry=2300 yield=2300)
20638.773 [DETECTOR] Livelock confirmed after 3 idle polls
20639.039 [RELEASE ] T2 released R2
20639.094 [RELEASE ] T0 released R0
20639.541 [ACQUIRE ] T1 acquired R2
20639.561 [RELEASE ] T1 released R2
20639.567 [RELEASE ] T1 released R1
Completed result: livelock
Enter the .dlo file path (or 'q' to exit): q
Goodbye user =w=
```

</details>

## Scenarios
The repository has some premade scenarios, written in DLO. Note that since the `dlo_runner.c` allocates memory with 0-based index, the logged threads and resources will have their ID one lower than what is declared in the scenario files. This only holds if the scenario files declare the threads and resources from 1, 2, 3, ... and in ascending order. This is just a quirk to know. 

| Workload type | Blocking | Nonblocking | Bounded retry | Ordered | Prevention | Avoidance |
|---|---|---|---|---|---|---|
| Circular dependency | `circular_blocking.dlo` (Deadlock) | `circular_nonblocking.dlo` (Immediate failure) | `circular_bounded_retry.dlo` (Livelock) | `circular_ordered.dlo` | `circular_prevention.dlo` (Immediate failure) | `circular_avoidance.dlo` (Completed) |
| Contention: Convoy | `convoy_blocking.dlo` | N/A — No convoy due to immediate acquisition failure | `convoy_bounded_retry.dlo` (Negative test: livelock false positive) | N/A — Equivalent to blocking | N/A — Equivalent to blocking | N/A — Equivalent to blocking |
| Contention: Starvation (Unfair allocation) | `starvation_blocking.dlo` (Completed, no starvation detected) | N/A — Immediate acquisition failure | `starvation_bounded_retry.dlo` (Starvation detected) | N/A — Equivalent to blocking | N/A — Equivalent to blocking | N/A — Equivalent to blocking |
| Contention: Ordinary | `ordinary_contention_blocking.dlo` | N/A — Immediate acquisition failure | `ordinary_contention_bounded_retry.dlo` (Completed with limited retry activity) | N/A — Equivalent to blocking | N/A — Equivalent to blocking | N/A — Equivalent to blocking |
| Backward acquisition | `backward_acquisition_blocking.dlo` | N/A — No additional policy-specific behavior | N/A — No additional policy-specific behavior | `backward_acquisition_ordered.dlo` (Adversarial test: ordering violation) | N/A — Equivalent to blocking for this workload | N/A — No distinct safety violation demonstrated |
| Normal execution | `normal_execution_blocking.dlo` | `normal_execution_nonblocking.dlo` | `normal_execution_bounded_retry.dlo` | `normal_execution_ordered.dlo` | `normal_execution_prevention.dlo` | `normal_execution_avoidance.dlo` |

### Experimental coverage

- Total candidate configurations: 36
- Selected and executed configurations: 20
- Excluded configurations: 16

### Notation

- Scenario files follow the naming convention `<workload_type>_<policy_name>.dlo`.
- Each listed scenario has been implemented and functionally tested.
- Parenthetical annotations describe notable observed results or experimental purposes.
- N/A indicates a deliberately excluded configuration due to limited additional experimental value, rather than an unsupported workload.
- Policy equivalence refers to the relevant acquisition behavior under the specified workload, not necessarily identical performance or instrumentation overhead.

## Testing and Development

### Adding tests

1. Add a test source file in `tests/`.
2. Write the test using `assert`.
3. Register the executable in the CMake testing section.
4. Link it to the `project_core` library.
5. Enable warnings using the custom `enable_warnings()` function.
6. Register the test using `add_test()`.

Rebuild the project after adding or modifying tests.

For verbose test output, including messages printed by test
executables, use:

```bash
ctest --test-dir build --verbose
```
