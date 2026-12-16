# TheiaMCR_C Tests

This folder has the unit tests for the C++ / C library, the script that writes the CRA test report, and the Python comparison test against the TheiaMCR Python module.

No MCR board is needed for the unit tests.  The serial port is replaced by a byte-level mock board ([cpp/MockMCRBoard.h](cpp/MockMCRBoard.h)) that records every command the library writes and returns the replies of a real board (FW 5.3.1).  It can also simulate errors: error and malformed replies, no reply, a slow board, a board that keeps sending, write / read errors and an unplugged USB cable.

## Running the tests

### Quick run (one build)

```
cmake --preset tests
cmake --build build-tests --config Debug
ctest --preset tests
```

Or run the test program directly:

| Command | What it does |
|---------|--------------|
| `build-tests/Debug/TheiaMCR_tests.exe` | run all tests |
| `build-tests/Debug/TheiaMCR_tests.exe logging` | run the tests whose category or name contains `logging` |
| `build-tests/Debug/TheiaMCR_tests.exe --list` | list the tests |
| `build-tests/Debug/TheiaMCR_tests.exe -v` | show the library log output |
| `build-tests/Debug/TheiaMCR_tests.exe --junit results.xml` | also write a JUnit XML results file |

A full run takes about one minute.  Most of that time is the tests that wait for the 2 second reply time-out of a board that does not answer.

### Full run for the CRA evidence

```
python tests/run_all_tests.py --asan --linux
```

| Option | Builds tested |
|--------|---------------|
| (none) | Windows MSVC Debug and Release |
| `--asan` | + Windows MSVC AddressSanitizer |
| `--linux` | + Linux GCC Release, GCC AddressSanitizer + UndefinedBehaviorSanitizer, and libFuzzer (clang) in Docker |
| `--fuzz-seconds N` | libFuzzer run time (default 300 s) |
| `--ssh USER@HOST` | + Linux GCC Release and ASan/UBSan natively on a Linux machine over SSH (key login; needs cmake and g++) |
| `--hardware PORT` | + hardware check with a real MCR board on this computer (ex. `COM10`) |
| `--ssh-hardware PORT` | + hardware check with a real MCR board on the `--ssh` machine (ex. `/dev/ttyUSB0`) |
| `--lens TYPE` | lens for the hardware checks: `TL1250` (default) or `TL410` |
| `--unplug` | the hardware checks also test a lost USB connection: unplug the cable and plug it in again when asked (3 minutes each) |
| `--hardware-only` | run only the hardware checks named and keep every other result of the last run |
| `--no-windows` | keep the Windows results of the last run |
| `--report-only` | write the report from the results of the last run |

`--linux` needs Docker Desktop running.  The first run builds the `theiamcr-c-tests` image from [linux/Dockerfile](linux/Dockerfile) (Ubuntu 24.04, GCC, clang); later runs reuse it.  The repository is mounted read only; the results are written to `build-linux/`.

The script writes `tests/CRA-TR-003_TheiaMCR_C_<version>_UnitTests_<date>.md` and returns 0 if everything passed.  Copy the report to the CRA evidence folder `003_TheiaMCR_C`.  The report is not committed (`.gitignore`).

Full evidence run (Windows, Docker, the Linux machine and both boards):

```
python tests/run_all_tests.py --asan --linux --hardware COM10 --ssh theia@mint-linux-machine --ssh-hardware /dev/ttyUSB0
```

With one board, moved between the computers: run the full command with the board on one computer, then move the board and add the other hardware check.  The report has both.

```
python tests/run_all_tests.py --asan --linux --ssh theia@mint-linux-machine --hardware COM10
python tests/run_all_tests.py --hardware-only --ssh theia@mint-linux-machine --ssh-hardware /dev/ttyUSB0
```

## Hardware check

[cpp/hardware_check.cpp](cpp/hardware_check.cpp) (`TheiaMCR_hardware_check`, built with the tests) runs the library with a real MCR board and prints PASS / FAIL for each step: board identification, a refused second connection to the same port, firmware / serial number / motor setup reads, homing, moves (each must get the `74 00 0D` reply), IRC switching, rejected inputs and repeated queries.  It moves the lens but writes nothing to the board EEPROM.

```
build-tests/Release/TheiaMCR_hardware_check.exe COM10 TL1250
./TheiaMCR_hardware_check /dev/ttyUSB0 TL1250 --unplug      (--unplug: also unplug and reconnect the USB cable when asked)
```

## Test categories

The categories match the Python TheiaMCR test files and the security requirements in the CRA risk assessment (SW-xx in CRA-RA-002 / CRA-RA-003).

| Category | File | Requirement | What is tested |
|----------|------|-------------|----------------|
| `input_validation` | [cpp/test_input_validation.cpp](cpp/test_input_validation.cpp) | SW-01 | min, max, out-of-range, negative and INT_MIN / INT_MAX values for every public function; nothing is written to the port for an invalid value |
| `c_api` | [cpp/test_c_api.cpp](cpp/test_c_api.cpp) | SW-01, SW-02 | C interface: NULL handles and buffers, buffer sizes and truncation, motor initialization and homing (range checks, nothing sent for invalid values), no C++ exception crosses the C interface |
| `fuzz_sendCmd` | [cpp/test_fuzz_sendCmd.cpp](cpp/test_fuzz_sendCmd.cpp) | SW-02, SW-03 | random 0-500 byte commands through `sendCmd`; malformed, truncated, oversized, delayed, endless and random replies |
| `fuzz_target` | [cpp/test_fuzz_target.cpp](cpp/test_fuzz_target.cpp) | SW-03 | the libFuzzer target with 3000 fixed random inputs (runs in every build) |
| `error_handling` | [cpp/test_error_handling.cpp](cpp/test_error_handling.cpp) | SW-02, SW-03 | error replies, no reply and port failures for every board command; a failed move does not change the position and is not repeated |
| `no_unintended_motion` | [cpp/test_no_unintended_motion.cpp](cpp/test_no_unintended_motion.cpp) | SW-11 | no motion command on creation, init without homing, close or any error path |
| `device_identification` | [cpp/test_no_unintended_motion.cpp](cpp/test_no_unintended_motion.cpp) | SW-16 | only the firmware request is sent until a valid MCR firmware reply is received |
| `logging` | [cpp/test_logging.cpp](cpp/test_logging.cpp) | SW-13 | own logger only, event levels, no user folder above DEBUG, command bytes only at TRACE, log file set-up (in a child process) |
| `robustness` | [cpp/test_robustness.cpp](cpp/test_robustness.cpp) | SW-10 | repeated calls, memory growth, bounded time-outs, unplug and reconnect, separate instances on separate threads |
| `serial_port` | [cpp/test_serial_port.cpp](cpp/test_serial_port.cpp) | SW-10, SW-16 | missing port, a device that is not a serial port, exclusive port use and a pseudo-terminal board (Linux) |

Some Python tests have no C++ version: wrong-type arguments (str, None, float, NaN) can't be passed to the C++ and C functions because the compiler only accepts the declared types.  The report lists them.

## Fuzzing

[cpp/FuzzTarget.h](cpp/FuzzTarget.h) is a fuzz target for the board reply parsing.  The fuzz input is the whole conversation with the board: it chooses the API calls and gives every reply byte.  It runs in two ways:

- In every unit test run (`fuzz_target` category), with 3000 fixed random inputs.
- With libFuzzer in the Linux run (`--linux`), coverage-guided, with AddressSanitizer and UndefinedBehaviorSanitizer.  To run it by hand (clang on Linux):

  ```
  CC=clang CXX=clang++ cmake -B build-fuzz -DBUILD_FUZZERS=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo
  cmake --build build-fuzz
  build-fuzz/fuzz_mcr_replies -max_total_time=300 -max_len=600 corpus/
  ```

  A problem input is saved as `crash-...` / `timeout-...`.  Run the fuzzer with that file as the only argument to reproduce it.

## Adding a test

Add a `TEST(category, name)` function to the file for its category ([cpp/TestHarness.h](cpp/TestHarness.h)).  Use `Fixture f;` for an `MCRControl` connected to the mock board, `f.initMotors()` to set up the motors without moving them, and `f.board` to set replies or failures and to check the commands written.  `CHECK(cond)` and `CHECK_EQ(a, b)` record a failure and continue; `SKIP("reason")` skips the test.

## Comparison with the Python module

[test_compare_mcr.py](test_compare_mcr.py) runs the same operations through the Python TheiaMCR module and the C++ library (Python bindings, `ENABLE_PYTHON_BINDINGS=ON`) and checks they send the same bytes to the board.  It uses the in-memory simulator in [board_simulator.py](board_simulator.py); the hardware classes need a real board (`MCR_HARDWARE_PORT=COM10`).
