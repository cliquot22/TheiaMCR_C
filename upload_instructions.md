# TheiaMCR_C Development and Release Procedure

How to change the C++ library, test it, commit it, and publish a signed release for customers through the GitHub Actions pipeline.

**Contents**
1. [Edit and build locally](#1-edit-and-build-locally)
2. [Commit through a pull request](#2-commit-through-a-pull-request)
3. [Release a new version](#3-release-a-new-version)
4. [Customer delivery](#4-customer-delivery)

---

## 1. Edit and build locally

### Source files

| Type | Files |
|---|---|
| Headers | `include/TheiaMCR.h`, `include/TheiaMCR_C.h`, `include/SimpleSerial.h`, `include/SerialPort.h` |
| Sources | `src/TheiaMCR.cpp`, `src/TheiaMCR_C.cpp`, `src/SimpleSerial.cpp` |
| Python bindings (testing only) | `src/TheiaMCR_pybind11.cpp` |
| Unit tests | `tests/cpp/test_*.cpp`, mock board `tests/cpp/MockMCRBoard.h` (see `tests/README.md`) |
| Hardware check | `tests/cpp/hardware_check.cpp` |

### Build and run the unit tests

The unit tests use a mock MCR board, so no hardware is needed.

```powershell
cmake --preset tests
cmake --build build-tests --config Debug
ctest --preset tests
```

Build the Release library and check that it compiles with no warnings:

```powershell
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Output: `build/Release/TheiaMCR_C.dll` and `build/Release/TheiaMCR_C.lib` (Windows) or `build/libTheiaMCR_C.so` (Linux).

### Full test run

`tests/run_all_tests.py` builds and runs every test configuration and prints a summary; it writes no report (testing only).  No hardware is needed; a board adds the optional hardware checks.  Run it before the change is merged and before a release.

```powershell
python tests/run_all_tests.py --asan --linux --ssh <user>@<linux-host> --hardware COM4
python tests/run_all_tests.py --hardware-only --ssh <user>@<linux-host> --ssh-hardware /dev/ttyUSB0
```

`--linux` needs Docker Desktop running; `--ssh` needs SSH key login to a Linux machine with cmake and g++.  The second command adds the Linux hardware check after the board is moved to the Linux machine.  See `tests/README.md` for all options.  The CRA test report (CRA-TR-003) is made after the release, from the released code, with `tests/generate_CRA_evidence.py` ([Step C](#step-c--make-the-cra-evidence)).

### Optional checks

- **Python vs. C++ comparison:** build the bindings (`cmake --preset tests -DENABLE_PYTHON_BINDINGS=ON`, then build the `TheiaMCR_py` target), then from `tests/` run:
  ```powershell
  python -m pytest test_compare_mcr.py::TestPythonModule test_compare_mcr.py::TestCppModule test_compare_mcr.py::TestModuleComparison -v
  ```
- **Real board:** set the port and run the hardware tests (the `-k "not write"` filter skips the tests that write to the board EEPROM):
  ```powershell
  $env:MCR_HARDWARE_PORT = "COM4"
  python -m pytest test_compare_mcr.py::TestCppHardware test_compare_mcr.py::TestHardwareComparison -k "not write" -v -s
  ```
- **AddressSanitizer:** configure a separate build with `-DTHEIAMCR_SANITIZE=ON` and run the unit tests from it.

---

## 2. Commit through a pull request

Changes go to `main` through a pull request, so the automated checks (CodeQL, and the unit tests once the CI workflow is added) run on every change.  Don't push to `main` directly.

From the repository folder:

```powershell
git switch main
git pull
git switch -c <short-topic>               # e.g. fix-zoom-init
git add <files>
git commit -m "Describe the change (e.g. Update zoom init bounds)"
git push -u origin <short-topic>
gh pr create --fill                       # open the pull request into main
gh pr checks --watch                      # wait for the checks to pass
gh pr merge --merge --delete-branch       # merge, delete the branch on GitHub and locally
git switch main
git pull
```

If a check fails, fix it on the branch and push again.

---

## 3. Release a new version

### Step A — Build a draft release on GitHub (tag push)

> **Don't create the release on the GitHub website** ("Draft a new release" / "Publish release").  Publishing there
> creates the tag, which starts the release workflow, so the built packages land in a second, draft release and the
> published one has no packages.  The release is made only by pushing the tag (below) and running the signing
> script (Step B), which publishes it.  If it happened anyway, run Step B: the script adds the signed packages to
> the published release and deletes the draft.

1. Update the version number (\<VERSION\>) in all four places:
   - `CMakeLists.txt` — `project(TheiaMCR_C VERSION <VERSION>)`
   - `include/TheiaMCR.h` — `MCR_REVISION`
   - `pyproject.toml` — `version`
   - `history.txt` — add the entry for the version.
   - `release-notes/v<VERSION>.md` — the customer release notes for the GitHub release (see `release-notes/v3.5.2.md`). Without this file the `history.txt` entry is used.
2. Merge the version change into `main` through a pull request (section 2), then tag the merged commit on `main` and push the tag:
   ```powershell
   git switch main
   git pull
   git tag v<VERSION>
   git push origin v<VERSION>
   ```
3. The release workflow (`.github/workflows/release.yml`) runs on Windows and Ubuntu Linux:
   - builds the library with the hardening flags and runs the unit tests — **the release stops if a test fails**
   - packages the Windows (`.dll`/`.lib`, **unsigned**), Linux (`.so`) and source zips
   - records a build attestation (provenance) for each package
   - creates a **draft** release with the three zips (customers can't see a draft)

### Step B — Sign the Windows DLL and publish (on this PC, YubiKey plugged in)

1. Wait for the release workflow to finish (GitHub **Actions** tab), then run in PowerShell from the repository folder:
   ```powershell
   .\scripts\sign_release.ps1 -Version <VERSION>
   ```
2. The script:
   - downloads the draft packages and verifies their build attestations
   - signs `lib\TheiaMCR_C.dll` with the EV certificate — **enter the YubiKey PIN when asked**
   - repackages the Windows zip and writes `SHA256SUMS.txt`
   - uploads them, removes the unsigned zip, and sets the release notes from `release-notes/v<VERSION>.md`
   - asks before publishing the release
   - if a release for the tag was already published, adds all packages and `SHA256SUMS.txt` to it instead, and asks before deleting the draft
3. Publishing the release starts the **CRA Security Evidence Report** workflow, which attaches the evidence report and SBOM to the release.

> If you answer "no" at the publish prompt, the signed draft stays ready. Publish it later with
> `gh release edit v<VERSION> --repo cliquot22/TheiaMCR_C --draft=false`.

### Step C — Make the CRA evidence

When the release is published and the **CRA Security Evidence Report** workflow has finished (GitHub **Actions** tab), make the CRA evidence from the released code (see "CRA evidence after a release" in `tests/README.md`; it needs a GitHub token):

```powershell
git fetch --tags
git checkout v<VERSION>
python tests/generate_CRA_evidence.py --asan --linux --ssh <user>@<linux-host> --hardware COM4 --out "<evidence folder>"
git checkout main
```

The script first checks the GitHub token, that release `v<VERSION>` exists (published, not a draft), and that this copy is exactly the tagged commit with no uncommitted changes; it stops with a message if not.  It then runs the tests, writes `CRA-TR-003_TheiaMCR_C_v<VERSION>_UnitTests_<date>.md`, collects the repository controls folder `CRA-GHS-003_TheiaMCR_C_v<VERSION>_RepoControls_<date>`, and attaches the test report to the release if all tests passed.  With one board, move it and run the same script with `--hardware-only --ssh <user>@<linux-host> --ssh-hardware /dev/ttyUSB0 --out "<evidence folder>"` (before `git checkout main`).  The test report is not attached when the release is created: only this step attaches it.

### Step D — Update the CRA risk assessment

Fill in the test results, version, date and evidence references (the test report and the repository controls folder from Step C; `cra-evidence-report.html` and the SBOM on the release) for the SW-xx security requirements, and update the risk register and findings summary if a result changes a risk.

### Step E — Archive the evidence

Copy `cra-evidence-report.html` and the SBOM file from the release into the CRA technical file evidence folder `003_TheiaMCR_C` (the test report and the repository controls folder are already there if Step C used it as `--out`).

---

## 4. Customer delivery

Customers download the library from the GitHub releases page; there is no package registry for C++.

1. **Point customers to the releases page** (or link it from the website documentation):
   <https://github.com/cliquot22/TheiaMCR_C/releases>

2. **Tell them what to download:**
   Replace "\<VERSION\>" with the latest version number.  

   | Customer | Download | Use |
   |---|---|---|
   | C++ / C / LabVIEW / MATLAB | `theiaMCR_C-v<VERSION>-windows-x64.zip` or `theiaMCR_C-v<VERSION>-linux-x64.zip` | Extract, add `include/` to the compiler settings, link the `.lib` / `.so` (see README.md) |
   | Embedded / custom platforms | `theiaMCR_C-v<VERSION>-source.zip` | Add the source files to their own build system |

3. **Verifying a download:** customers can check the files with `SHA256SUMS.txt` (`sha256sum -c SHA256SUMS.txt` on Linux, `Get-FileHash <file> -Algorithm SHA256` on Windows) and the Linux and source packages with `gh attestation verify <zip> --repo cliquot22/TheiaMCR_C`. The Windows DLL is signed by Theia Technologies LLC (its build attestation is for the DLL before signing, checked by the signing script).

4. **Python users:** the pybind11 module (`TheiaMCR_py`) is only used for development testing (`tests/test_compare_mcr.py`) and is not published (the `theiamcr-c` 3.5.0 upload on PyPI is yanked). Python users should install the TheiaMCR package:
   ```
   pip install TheiaMCR
   ```
