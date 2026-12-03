# Tests

This is a collection of tests for the libwebp libraries, covering unit tests and
fuzzing through the APIs. Additional test vector coverage can be found at:
https://chromium.googlesource.com/webm/libwebp-test-data

## Building

### Unit Tests

Follow the build instructions in `doc/building.md` for libwebp.

`-DWEBP_BUILD_TESTS=ON` can be used to compile and run the unit tests:

```shell
$ cmake -B ./build -S . -DWEBP_BUILD_TESTS=ON
$ cmake --build build
$ ctest --test-dir build --output-on-failure
```

### Fuzzers

Follow the [build instructions](../doc/building.md) for libwebp, optionally
adding build flags for various sanitizers (e.g., -fsanitize=address).

`-DWEBP_BUILD_FUZZTEST=ON` can then be used to compile the fuzzer targets:

```shell
$ cmake -B ./build -S . -DWEBP_BUILD_FUZZTEST=ON
$ make -C build
```
