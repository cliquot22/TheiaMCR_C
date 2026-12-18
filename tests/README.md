# TheiaMCR_C Tests

This folder has the unit tests for the C++ / C library, the scripts that run them (`run_all_tests.py`) and make the CRA evidence after a release (`generate_CRA_evidence.py`), and the Python comparison test against the TheiaMCR Python module.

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

### Full suite (testing)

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

`--linux` needs Docker Desktop running.  The first run builds the `theiamcr-c-tests` image from [linux/Dockerfile](linux/Dockerfile) (Ubuntu 24.04, GCC, clang); later runs reuse it.  The repository is mounted read only; the results are written to `build-linux/`.

The script prints a summary and returns 0 if everything passed.  It writes no report: the JUnit results and logs stay in the build folders (`build-tests/`, `build-asan/`, `build-linux/`, `build-ssh/`).  The CRA test report is made after the release with `generate_CRA_evidence.py` (next section).

Everything, with the Linux machine and both boards:

```
python tests/run_all_tests.py --asan --linux --hardware COM10 --ssh theia@mint-linux-machine --ssh-hardware /dev/ttyUSB0
```

With one board, moved between the computers: run the full command with the board on one computer, then move the board and add the other hardware check.

```
python tests/run_all_tests.py --asan --linux --ssh theia@mint-linux-machine --hardware COM10
python tests/run_all_tests.py --hardware-only --ssh theia@mint-linux-machine --ssh-hardware /dev/ttyUSB0
```

### CRA evidence after a release: generate_CRA_evidence.py

Run it once per release, after the release is published (`scripts/sign_release.ps1`) and the CRA Security Evidence Report workflow has finished (release Step C in [../upload_instructions.md](../upload_instructions.md#step-c--make-the-cra-evidence)):

```
python tests/generate_CRA_evidence.py --asan --linux --hardware COM10 --ssh theia@mint-linux-machine --ssh-hardware /dev/ttyUSB0 --out "<evidence folder>"
```

1. **Checks first,** and stops with a message (before the tests run) if one fails:
   - the GitHub token works (see [Repository controls check and the GitHub token](#repository-controls-check-and-the-github-token));
   - the GitHub release for this version exists (`MCR_REVISION` in `include/TheiaMCR.h`, e.g. `v.3.5.3` → release tag `v3.5.3`, the tag that started `release.yml`).  A draft release does not count: publish it first;
   - this copy is exactly the released code: at the release tag's commit, with no uncommitted changes.  Check it out first with `git fetch --tags` and `git checkout v3.5.3`, and go back with `git checkout main`.
2. **Runs the tests** with the same options as `run_all_tests.py` (table above) and writes the test report `CRA-TR-003_TheiaMCR_C_<version>_UnitTests_<date>.md`.
3. **Collects the repository controls** folder `CRA-GHS-003_TheiaMCR_C_<tag>_RepoControls_<date>` (`.github/scripts/collect_repo_controls.py`, the same script as in the TheiaMCR repository).
4. **Attaches the test report to the GitHub release** (replacing a file with the same name), only if all tests passed.  The release is public.

Both go into the `--out` folder (default: `tests/`, where `.gitignore` keeps them out of the repository).  Give the CRA technical file evidence folder `003_TheiaMCR_C` as `--out` so they are archived directly.  The script ends with a summary; it returns 0 only if all tests passed, the repository controls have no FAIL and the report was attached.

With one board, moved between the computers: run the full command with the board on one computer, then move the board and run `generate_CRA_evidence.py --hardware-only --ssh theia@mint-linux-machine --ssh-hardware /dev/ttyUSB0 --out "<evidence folder>"`.  The report then has both hardware checks and both commands; it is attached again (the earlier one is replaced).  `--report-only` writes the report (and the rest of the evidence) from the results of the last run.  `--hardware-only`, `--report-only` and `--no-windows` run the same checks first, and they only use results of an earlier `generate_CRA_evidence.py` run of the same release commit: results of a `run_all_tests.py` run are never used as evidence.

### Test of the security report workflow script (cra-evidence-report.html)

Not the unit test report: `cra-evidence-report.html` is the security report (CodeQL, Dependabot and secret-scanning alerts, SBOM) that the `cra-security-report` GitHub workflow makes with `.github/scripts/generate_cra_report.py` when a release is published.  It tests the release tooling, not the library, so it is not part of the unit tests.  The script has no test of its own in this repository; its test is in the TheiaMCR repository (`.github/tests/test_cra_report_script.py`).  The unit test report (CRA-TR-003) is made by `generate_CRA_evidence.py` (above).

### Repository controls check and the GitHub token

`.github/scripts/collect_repo_controls.py` reads the repository settings from GitHub (branch rules, release runs, 2FA, collaborators, workflow token permissions, secret names, pinned actions) and saves them as evidence.  Run it once per release, after the release workflows have finished; `generate_CRA_evidence.py` runs it for you.  To run it on its own, or for all three repositories at once:

```
python .github/scripts/collect_repo_controls.py --repo cliquot22/TheiaMCR --repo cliquot22/TheiaMCR_C --repo cliquot22/lensIQ --out "<evidence folder>"
```

It creates one `CRA-GHS-00x_<repository>_<release>_RepoControls_<date>` folder per repository with a `SUMMARY.md`, e.g. `CRA-GHS-003_TheiaMCR_C_v3.5.3_RepoControls_2026-12-18`.  The release is the `--tag` given, or the latest release.  Keep these folders in the CRA technical file, not in the repository (`.gitignore` excludes them).  The script is copied unchanged from the TheiaMCR repository (its messages refer to TheiaMCR's `tests/README_ALL_TESTS.md`; for TheiaMCR_C the same instructions are here).

**When the token is needed.**  Only for this script and `generate_CRA_evidence.py`, which uses it.  Being logged in to the GitHub website does not help: a script in a terminal connects to GitHub's API separately from the browser and needs its own credential.  An invalid or expired token stops `generate_CRA_evidence.py` before the tests with a message (GitHub answers 401 to every request with a bad token, even for a public repository).  Without a token `collect_repo_controls.py` still runs the public checks, but 2FA, collaborators, workflow token permissions, secrets and the actions policy are marked NOT RUN.  The token is **not** needed to run the unit tests, push with git (git has its own saved login), push a release tag or run `scripts/sign_release.ps1` (it uses the GitHub CLI login); the GitHub workflows get their own token automatically.

**Creating the token** (a classic personal access token, valid for 30 days):
1. On GitHub: profile picture → *Settings* → *Developer settings* → *Personal access tokens* → *Tokens (classic)* → *Generate new token* → *Generate new token (classic)*.
2. *Note*: e.g. `CRA repo controls`.  *Expiration*: *30 days*.
3. Scopes:
   - `repo`: read the repository settings, rules, collaborators and secret names, and attach the test report to the release.
   - `workflow`: lets the token change workflow files.  The scripts do not need it; only tick it if you also use the token to push workflow changes.
   - `read:org` (under `admin:org`): needed if you store the token in the GitHub CLI (`gh auth login`).
   - `read:user` (under `user`): read the account's 2FA status.
4. *Generate token*, and copy the token straight away: GitHub shows it only once.

The token is a password: never put it in a script, a file in the repository, or a chat.  If it is exposed, delete it on the same GitHub page.  After 30 days it stops working; create a new one for the next release.

**Using the token.**  Either paste it each time you run the script, in the same PowerShell window:

```powershell
$s = Read-Host "GitHub token" -AsSecureString
$env:GH_TOKEN = [Net.NetworkCredential]::new('', $s).Password
python tests/generate_CRA_evidence.py --asan --linux --out "<evidence folder>"
Remove-Item Env:GH_TOKEN
```

(`Read-Host -AsSecureString` hides the token and keeps it out of the PowerShell history; the variable only exists in that window.)  Or store it once in the GitHub CLI (https://cli.github.com): run `gh auth login`, choose *GitHub.com* → *Paste an authentication token*, and paste it.  The CLI keeps it in Windows Credential Manager and the scripts find it automatically until it expires.  If you logged in to the GitHub CLI through the browser instead, add the scope the 2FA check needs once with `gh auth refresh -h github.com -s read:user`.  A token in `GH_TOKEN` is always used before the CLI login.

**Reading the result.**  `SUMMARY.md` ends with the overall result and a "Still needed" list.  TheiaMCR_C does not publish to PyPI, so the PyPI 2FA check is N/A here.

## Hardware checks (real board)

The unit tests never use a real board.  [cpp/hardware_check.cpp](cpp/hardware_check.cpp) (`TheiaMCR_hardware_check`, built with the tests) runs the library with a real MCR board and prints PASS / FAIL for each step: board identification, a refused second connection to the same port, firmware / serial number / motor setup reads, homing, moves (each must get the `74 00 0D` reply), IRC switching, rejected inputs and repeated queries.  It moves the lens but writes nothing to the board EEPROM.

```
build-tests/Release/TheiaMCR_hardware_check.exe COM10 TL1250
./TheiaMCR_hardware_check /dev/ttyUSB0 TL1250 --unplug      (--unplug: also unplug and reconnect the USB cable when asked)
```

`run_all_tests.py` / `generate_CRA_evidence.py` build and run it with `--hardware` / `--ssh-hardware`; `ctest` never runs it (it is not registered as a test).  [test_compare_mcr.py](test_compare_mcr.py) is not part of the unit tests either (neither script nor `ctest` runs it); its hardware classes (`TestCppHardware`, `TestHardwareComparison`) use the port in `HARDWARE_PORT` (default `COM4`), so set `MCR_HARDWARE_PORT=none` when running that file without a board.  Name any new stand-alone hardware test script `HW_test_*.py` (or `HW_test_*.cpp`), so pytest and unittest discovery (`test_*.py`, `*_test.py`) never pick it up and try to open a port during a unit test run.

## Test categories

The categories match the Python TheiaMCR test files and the security requirements in the CRA risk assessment (SW-xx in CRA-RA-002 / CRA-RA-003).

| Category | File | Requirement | What is tested |
|----------|------|-------------|----------------|
| `input_validation` | [cpp/test_input_validation.cpp](cpp/test_input_validation.cpp) | SW-01 | min, max, out-of-range, negative and INT_MIN / INT_MAX values for every public function; nothing is written to the port for an invalid value |
| `c_api` | [cpp/test_c_api.cpp](cpp/test_c_api.cpp) | SW-01, SW-02 | C interface: NULL handles and buffers, buffer sizes and truncation, no C++ exception crosses the C interface |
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
