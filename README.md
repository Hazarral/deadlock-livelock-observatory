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
cmake --build build --parallel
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
scenarios/livelock.dlo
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
Enter the .dlo file path (or 'q' to exit): /home/hazarral/deadlock-livelock-observatory/scenarios/livelock.dlo
86046.128 [ACQUIRE ] T0 acquired R0
86046.729 [ACQUIRE ] T3 acquired R3
86047.124 [ACQUIRE ] T1 acquired R1
86047.207 [ACQUIRE ] T2 acquired R2
86052.285 [RELEASE ] T3 released R3
86058.980 [WORKER  ] T0 R1 failed (err=16) retry=1 yield=1
86059.031 [WORKER  ] T0 R1 failed (err=16) retry=100 yield=100
86059.042 [WORKER  ] T2 R0 failed (err=16) retry=1 yield=1
86059.054 [WORKER  ] T2 R0 failed (err=16) retry=100 yield=100
86060.041 [WORKER  ] T1 R2 failed (err=16) retry=1 yield=1
86060.096 [WORKER  ] T1 R2 failed (err=16) retry=100 yield=100
86060.204 [WORKER  ] T0 R1 failed (err=16) retry=200 yield=200
86060.223 [WORKER  ] T2 R0 failed (err=16) retry=200 yield=200
86061.178 [WORKER  ] T1 R2 failed (err=16) retry=200 yield=200
86061.433 [WORKER  ] T2 R0 failed (err=16) retry=300 yield=300
86061.474 [WORKER  ] T0 R1 failed (err=16) retry=300 yield=300
86062.558 [WORKER  ] T0 R1 failed (err=16) retry=400 yield=400
86062.639 [WORKER  ] T2 R0 failed (err=16) retry=400 yield=400
86062.726 [WORKER  ] T1 R2 failed (err=16) retry=300 yield=300
86063.762 [WORKER  ] T0 R1 failed (err=16) retry=500 yield=500
86063.888 [WORKER  ] T1 R2 failed (err=16) retry=400 yield=400
86063.954 [WORKER  ] T2 R0 failed (err=16) retry=500 yield=500
86065.023 [WORKER  ] T1 R2 failed (err=16) retry=500 yield=500
86065.241 [WORKER  ] T2 R0 failed (err=16) retry=600 yield=600
86065.437 [WORKER  ] T0 R1 failed (err=16) retry=600 yield=600
86066.414 [WORKER  ] T2 R0 failed (err=16) retry=700 yield=700
86066.506 [WORKER  ] T1 R2 failed (err=16) retry=600 yield=600
86066.624 [WORKER  ] T0 R1 failed (err=16) retry=700 yield=700
86067.644 [WORKER  ] T2 R0 failed (err=16) retry=800 yield=800
86067.769 [WORKER  ] T1 R2 failed (err=16) retry=700 yield=700
86067.834 [WORKER  ] T0 R1 failed (err=16) retry=800 yield=800
86068.914 [WORKER  ] T0 R1 failed (err=16) retry=900 yield=900
86068.995 [WORKER  ] T2 R0 failed (err=16) retry=900 yield=900
86069.054 [WORKER  ] T1 R2 failed (err=16) retry=800 yield=800
86069.944 [WORKER  ] T0 R1 failed (err=16) retry=1000 yield=1000
86070.234 [WORKER  ] T1 R2 failed (err=16) retry=900 yield=900
86070.327 [WORKER  ] T2 R0 failed (err=16) retry=1000 yield=1000
86071.191 [WORKER  ] T0 R1 failed (err=16) retry=1100 yield=1100
86071.425 [WORKER  ] T1 R2 failed (err=16) retry=1000 yield=1000
86071.716 [WORKER  ] T2 R0 failed (err=16) retry=1100 yield=1100
86072.478 [WORKER  ] T0 R1 failed (err=16) retry=1200 yield=1200
86072.781 [WORKER  ] T2 R0 failed (err=16) retry=1200 yield=1200
86072.869 [WORKER  ] T1 R2 failed (err=16) retry=1100 yield=1100
86073.645 [WORKER  ] T0 R1 failed (err=16) retry=1300 yield=1300
86073.900 [WORKER  ] T2 R0 failed (err=16) retry=1300 yield=1300
86074.061 [WORKER  ] T1 R2 failed (err=16) retry=1200 yield=1200
86074.811 [WORKER  ] T0 R1 failed (err=16) retry=1400 yield=1400
86075.076 [WORKER  ] T2 R0 failed (err=16) retry=1400 yield=1400
86075.254 [WORKER  ] T1 R2 failed (err=16) retry=1300 yield=1300
86075.990 [WORKER  ] T0 R1 failed (err=16) retry=1500 yield=1500
86076.318 [WORKER  ] T1 R2 failed (err=16) retry=1400 yield=1400
86076.400 [WORKER  ] T2 R0 failed (err=16) retry=1500 yield=1500
86077.213 [WORKER  ] T0 R1 failed (err=16) retry=1600 yield=1600
86077.420 [WORKER  ] T1 R2 failed (err=16) retry=1500 yield=1500
86077.536 [WORKER  ] T2 R0 failed (err=16) retry=1600 yield=1600
86078.674 [WORKER  ] T0 R1 failed (err=16) retry=1700 yield=1700
86078.965 [WORKER  ] T1 R2 failed (err=16) retry=1600 yield=1600
86078.986 [WORKER  ] T2 R0 failed (err=16) retry=1700 yield=1700
86080.653 [WORKER  ] T1 R2 failed (err=16) retry=1700 yield=1700
86080.681 [WORKER  ] T2 R0 failed (err=16) retry=1800 yield=1800
86080.723 [WORKER  ] T0 R1 failed (err=16) retry=1800 yield=1800
86081.745 [WORKER  ] T2 R0 failed (err=16) retry=1900 yield=1900
86081.805 [WORKER  ] T1 R2 failed (err=16) retry=1800 yield=1800
86081.820 [WORKER  ] T0 R1 failed (err=16) retry=1900 yield=1900
86082.848 [WORKER  ] T1 R2 failed (err=16) retry=1900 yield=1900
86082.927 [WORKER  ] T0 R1 failed (err=16) retry=2000 yield=2000
86083.006 [WORKER  ] T2 R0 failed (err=16) retry=2000 yield=2000
86084.186 [WORKER  ] T0 R1 failed (err=16) retry=2100 yield=2100
86084.226 [WORKER  ] T1 R2 failed (err=16) retry=2000 yield=2000
86084.293 [WORKER  ] T2 R0 failed (err=16) retry=2100 yield=2100
86085.335 [WORKER  ] T0 R1 failed (err=16) retry=2200 yield=2200
86085.383 [WORKER  ] T2 R0 failed (err=16) retry=2200 yield=2200
86085.409 [WORKER  ] T1 R2 failed (err=16) retry=2100 yield=2100
86086.444 [WORKER  ] T0 R1 failed (err=16) retry=2300 yield=2300
86086.496 [WORKER  ] T2 R0 failed (err=16) retry=2300 yield=2300
86086.659 [WORKER  ] T1 R2 failed (err=16) retry=2200 yield=2200
86086.938 [DETECTOR] Livelock confirmed after 3 idle polls
86087.565 [RELEASE ] T0 released R0
86087.608 [ACQUIRE ] T2 acquired R0
86087.654 [RELEASE ] T2 released R0
86087.688 [RELEASE ] T2 released R2
86087.738 [ACQUIRE ] T1 acquired R2
86087.760 [RELEASE ] T1 released R2
86087.789 [RELEASE ] T1 released R1
Completed result: livelock
Enter the .dlo file path (or 'q' to exit): 

```
</details>

## Scenarios
The repository has some premade scenarios, written in DLO. Note that since the `dlo_runner.c` allocates memory with 0-based index, the logged threads and resources will have their ID one lower than what is declared in the scenario files. This only holds if the scenario files declare the threads and resources from 1, 2, 3, ... and in ascending order. This is just a quirk to know. 

| Scenario | Demonstrated behavior |
|---|---|
| `deadlock.dlo` | Circular resource dependency |
| `livelock.dlo` | Repeated acquisition attempts without progress |
| `starvation.dlo` | Unfair resource allocation |
| `contention.dlo` | Resource contention and convoy effect |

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
