# TheiaMCR_C documentation

C++ and C library for the Theia Technologies **MCR series motor control boards** (MCR IQ 400, 500 and 600). It drives the focus, zoom, iris and IR-cut filter (IRC) motors of Theia motorized lenses over a USB virtual COM port.

> [!NOTE]
> These pages describe the code in this branch. For a released version, open the `docs/` folder of that release's tag, or of the source package `theiaMCR_C-v<version>-source.zip`.

## Start here

- [Getting started](getting-started.md): download, add to your project, first program

## Guides by task

| Task | Guide |
|---|---|
| Connect to the board and initialize (home) the motors | [Connect and initialize](guides/connect-and-initialize.md) |
| Move focus, zoom and iris (absolute or relative) | [Move the motors](guides/move-motors.md) |
| Switch the IR-cut filter (day/night) | [Switch the IR filter](guides/ir-filter.md) |
| Turn logging on or off, find the log file | [Logging](guides/logging.md) |
| Read the board serial number and firmware revision | [Board information](guides/board-information.md) |
| Change speeds, the PI limit, or the board EEPROM setup | [Motor settings](guides/motor-settings.md) |
| Recover after a USB disconnect, fix common problems | [Troubleshooting](guides/troubleshooting.md) |

## Reference

- [C++ API](reference/cpp-api.md): `MCRControl` and `Motor` (`TheiaMCR.h`)
- [C API](reference/c-api.md): flat C functions (`TheiaMCR_C.h`) for C, LabVIEW, MATLAB, C# or Python `ctypes`
- [Lens parameters](lens-parameters.md): step counts and PI positions for each lens

The headers `include/TheiaMCR.h` and `include/TheiaMCR_C.h` have a Doxygen comment for every public function. To build HTML reference pages from them, run `doxygen docs/Doxyfile` from the repository root (output in `build-docs/html`).

## Python

Python users: use the [TheiaMCR Python package](https://github.com/cliquot22/TheiaMCR) (`pip install TheiaMCR`), which has the same API.

## Maintaining these pages

The code examples are compiled with the unit tests (`-DBUILD_TESTS=ON`, needs Python 3), so an example that no longer matches the API fails the build:

- ` ```cpp ` blocks with `int main(` are compiled as they are. Other ` ```cpp ` blocks are compiled inside a function that has `TheiaMCR::MCRControl& MCR` as its parameter.
- ` ```c ` blocks are compiled as C. ` ```python ` blocks are checked for syntax.
- Put `<!-- signature -->` on the line before a block that only shows a declaration, so it isn't compiled.

See `scripts/check_doc_snippets.py`.
