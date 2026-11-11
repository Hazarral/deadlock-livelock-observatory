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

# Tests
To add new tests, follow these steps:
- Add your test file in `tests/`
- Write the test using assert for simplicity (until we need more complicated methods)
- Add this executable under its own name in CMake testing section
- Link it to the `project_core` library
- Enable warnings for it via the custom `enable_warnings()` function
- Add test

To build the test, use the same method:
```bash
cmake --build build
```

And to run them with actual stderr output, use ctest:
```bash
ctest --test-dir build --output-on-failure
```

For a more verbose output which displays the custom printf messages in the main function of the test files, use:
```bash
ctest --test-dir build --verbose
```