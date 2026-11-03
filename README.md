# deadlock-livelock-observatory
An OS project about Adversarial Deadlock and Livelock Observatory, making a multithreaded resource manager with a workload generator with reproducible race conditions.

## Build and run
The project uses CMake which is configured to track all files in `include/` and `src/`, to build:

```bash
cmake --build build
```

And then to run:

```bash
./build/deadlock_livelock_observatory
```

The output at the moment of writing this (2026/11/03, 8:42PM) is
```
Welcome to Deadlock-Livelock Observatory :3

```