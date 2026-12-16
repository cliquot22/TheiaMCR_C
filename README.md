# TheiaMCR_C

C++ and C library for the [Theia Technologies](https://www.theiatech.com) **MCR series motor control boards** (MCR IQ 400, 500 and 600). It drives the focus, zoom, iris and IR-cut filter (IRC) motors of Theia motorized lenses over a USB virtual COM port.

```cpp
#include "TheiaMCR.h"

int main() {
    TheiaMCR::MCRControl MCR("COM4");     // open the board
    MCR.focusInit(8390, 7959);            // TL1250 lens: steps, PI position (moves to home)
    MCR.focus.moveAbs(4000);              // move focus to step 4000
}
```

## Documentation

**[docs/](docs/README.md)**: getting started, guides by task, and the C++ and C API reference.

| | |
|---|---|
| [Getting started](docs/getting-started.md) | Download, add to your project, first program |
| [Connect and initialize](docs/guides/connect-and-initialize.md) | Open the board, home the motors |
| [Move the motors](docs/guides/move-motors.md) | Absolute and relative moves |
| [Switch the IR filter](docs/guides/ir-filter.md) | Day/night filter |
| [Logging](docs/guides/logging.md) | Log levels and log files |
| [Board information](docs/guides/board-information.md) | Serial number and firmware revision |
| [Troubleshooting](docs/guides/troubleshooting.md) | Common problems, reconnecting, thread safety |
| [C++ API](docs/reference/cpp-api.md) · [C API](docs/reference/c-api.md) · [Lens parameters](docs/lens-parameters.md) | Reference |

## Which interface should I use?

| You are writing... | Use |
|---|---|
| A C++ application | `TheiaMCR.h`: C++ classes, full API |
| C, LabVIEW, MATLAB, C#, or another language that loads a shared library | `TheiaMCR_C.h` with `TheiaMCR_C.dll` / `libTheiaMCR_C.so` ([C API](docs/reference/c-api.md)) |
| A Python script | The [TheiaMCR Python package](https://github.com/cliquot22/TheiaMCR) (`pip install TheiaMCR`), same API |

## Get the library

Download the package for your platform from [Releases](https://github.com/cliquot22/TheiaMCR_C/releases): `theiaMCR_C-v<version>-windows-x64.zip`, `-linux-x64.zip` or `-source.zip`. Each binary package has `include/` and `lib/`. See [Getting started](docs/getting-started.md) for CMake and Visual Studio setup and for checking the download.

The library is released only as these GitHub release packages.

### Build from source

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Requires a C++17 compiler (MSVC, GCC or Clang) and CMake 3.15 or later. Build options:

| Option | Builds |
|---|---|
| `-DBUILD_EXAMPLES=ON` | `Example_3.5`, the console example ([examples/cpp/Example_3.5.cpp](examples/cpp/Example_3.5.cpp)): `Example_3.5 COM4 TL1250 1 3` |
| `-DBUILD_TESTS=ON` | Unit tests with a mock board, the hardware check, and the docs code examples (compile check) |
| `-DENABLE_PYTHON_BINDINGS=ON` | `TheiaMCR_py`, a pybind11 module used only to compare the C++ library with the Python module in tests. Not released |

## Unit tests

The unit tests use a byte-level mock MCR board, so no hardware is needed. They cover input validation (C++ and C interfaces), error handling, fuzzing, no unintended motor movement, board identification, logging, robustness and the serial port.

```bash
cmake --preset tests
cmake --build build-tests --config Debug
ctest --preset tests
```

`python tests/run_all_tests.py` runs the tests in several build configurations (Windows, and Linux in Docker with sanitizers and libFuzzer) and writes the CRA test report. See [tests/README.md](tests/README.md).

## Security

Report vulnerabilities as described in [SECURITY.md](SECURITY.md). Release packages come with SHA-256 checksums, and the Windows DLL is signed. See [Getting started](docs/getting-started.md#verify-the-download-recommended).

## License

[BSD-3-Clause](LICENSE). Copyright 2023–2026 Theia Technologies.

## Contact

Mark Peterson — Theia Technologies  
[mpeterson@theiatech.com](mailto:mpeterson@theiatech.com)
