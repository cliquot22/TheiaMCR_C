# TheiaMCR_C

C++ library for the Theia Technologies **MCR series motor control boards** (MCR IQ 400, 500 and 600). It drives the focus, zoom, iris and IR-cut filter (IRC) motors of Theia motorized lenses over a USB virtual COM port.

```cpp
#include "TheiaMCR.h"

TheiaMCR::MCRControl MCR("COM4");      // open the board
MCR.focusInit(8390, 7959);             // TL1250 lens: steps, PI position
MCR.focus.moveAbs(4000);               // move focus to step 4000
```

> [!TIP]
> New here? Start with **[Getting started](Getting-started)**.

## Documentation

| Page | What's in it |
|---|---|
| [Getting started](Getting-started) | Download, add to your project, first program |
| [Initialization functions](Initialization-functions) | `MCRControl`, motor initialization, closing the connection |
| [Motor movement functions](Motor-movement-functions) | `home`, `moveAbs`, `moveRel`, IRC `state` |
| [Information and setting functions](Information-and-setting-functions) | Firmware and serial number, speeds, limits, board EEPROM setup, communication check |
| [C API](C-API) | Flat C functions in `TheiaMCR_C.h` for C, LabVIEW, MATLAB or Python `ctypes` |
| [Logging and troubleshooting](Logging-and-troubleshooting) | Log levels, log files, common problems |

## How it works

```mermaid
flowchart LR
    A[Your application] -->|TheiaMCR_C library| B[USB virtual COM port]
    B --> C[MCR board]
    C --> D[Focus]
    C --> E[Zoom]
    C --> F[Iris]
    C --> G[IRC filter]
```

The MCR board uses a byte-string command protocol. The library builds the commands, sends them, checks the board's replies and keeps track of each motor's step position. Create one `MCRControl` object for the board, then initialize each motor before moving it.

## Which package should I use?

| You are writing... | Use |
|---|---|
| A C++ application | `TheiaMCR.h`: the C++ classes, full API |
| C, LabVIEW, MATLAB, or another language that loads a shared library | `TheiaMCR_C.h` with `TheiaMCR_C.dll` / `libTheiaMCR_C.so`. See [C API](C-API) |
| A Python script | The [TheiaMCR Python package](https://github.com/cliquot22/TheiaMCR) (`pip install TheiaMCR`) with the same API |

## Requirements

- MCR board firmware 5.x or later
- Windows x64 or Linux x64 (prebuilt packages), or any platform with a C++17 compiler and CMake 3.15+ (build from source)

## Important notes

- **Not thread-safe.** Use each `MCRControl` object from one thread at a time. See [Logging and troubleshooting](Logging-and-troubleshooting#thread-safety).
- **Functions don't throw.** They return `false`, `-1`, `0` or an empty string on error and write a warning to the log.
- **Lens parameters** (step counts and PI positions) come from the lens specification sheet. See [Initialization functions](Initialization-functions#lens-parameters).

## Links

- [Releases](https://github.com/cliquot22/TheiaMCR_C/releases): prebuilt packages and release notes
- [README](https://github.com/cliquot22/TheiaMCR_C#readme): build options, unit tests
- [MCR board documentation](https://www.theiatech.com/lenses/accessories/mcr/)
- [Security policy](https://github.com/cliquot22/TheiaMCR_C/security/policy): reporting vulnerabilities
