`TheiaMCR_C.h` gives the library a flat C interface (`extern "C"`) for use from C, or from any language that can load a shared library: LabVIEW, MATLAB, C#, Python `ctypes` and others.

| Platform | Library |
|---|---|
| Windows | `TheiaMCR_C.dll` (link `TheiaMCR_C.lib`) |
| Linux | `libTheiaMCR_C.so` |

## Conventions

- **Handles:** `MCR_Create` returns an opaque `MCRControlHandle`. Pass it to every other function and free it with `MCR_Destroy`.
- **Return values:** `1` means success and `0` means error. A `NULL` handle is accepted and returns `0`.
- **Exceptions:** C++ exceptions never cross the C boundary.
- **Strings:** read functions copy into your buffer, cut to `maxLen − 1` characters and always NUL-terminated. On error, the buffer is set to an empty string.
- **Threads:** the same thread-safety rules as the C++ API apply (one thread per handle).

> [!IMPORTANT]
> Initialize a motor (`MCR_FocusInit` etc.) before moving it. Moves on a motor that isn't initialized return `0`. The motor initialization functions were added in v3.5.3.

## Functions

### Connection

| Function | Description |
|---|---|
| `MCRControlHandle MCR_Create(const char* portName)` | Open the board with default logging (log file on, info level). Returns `NULL` only if `portName` is `NULL` or allocation fails, so check `MCR_IsInitialized` |
| `MCRControlHandle MCR_CreateEx(const char* portName, int logFiles, int moduleDebugLevel, int communicationDebugLevel)` | Same as above, with the [constructor options](Initialization-functions#mcrcontrol) (non-zero = on) |
| `void MCR_Destroy(MCRControlHandle h)` | Close the port and free the handle |
| `int MCR_IsInitialized(MCRControlHandle h)` | `1` if the board is connected |
| `void MCR_SetLogLevel(int level)` | 0 = off, 1 = error, 2 = warn, 3 = info, 4 = debug, 5 = trace |

### Board information

| Function | Description |
|---|---|
| `int MCR_ReadFWRevision(MCRControlHandle h, char* buffer, int maxLen)` | Firmware revision, e.g. `"5.3.1.0.0"` |
| `int MCR_ReadBoardSN(MCRControlHandle h, char* buffer, int maxLen)` | Serial number, e.g. `"055-001234"` |

### Motor initialization

The same as the [C++ init functions](Initialization-functions#focusinit). `move` non-zero = move to the home position now. `accel` is reserved: use `0`. `homingSpeed` `-1` = default speed.

| Function | Description |
|---|---|
| `int MCR_FocusInit(h, int steps, int pi, int move, int accel, int homingSpeed)` | Set up the focus motor |
| `int MCR_ZoomInit(h, int steps, int pi, int move, int accel, int homingSpeed)` | Set up the zoom motor |
| `int MCR_IrisInit(h, int steps, int move, int homingSpeed)` | Set up the iris motor |
| `int MCR_IRCInit(h)` | Set up the IR-cut filter |
| `int MCR_Focus_Home(h)`, `MCR_Zoom_Home(h)`, `MCR_Iris_Home(h)` | [home](Motor-movement-functions#home) |

### Motors

`speed` is in pps. `0` uses the motor's current speed. See [Motor movement functions](Motor-movement-functions) for how moves work.

| Function | Description |
|---|---|
| `int MCR_Focus_MoveAbs(h, int steps, int speed)` | [moveAbs](Motor-movement-functions#moveabs) |
| `int MCR_Focus_MoveRel(h, int steps, int speed)` | [moveRel](Motor-movement-functions#moverel) with backlash correction |
| `int MCR_Focus_GetCurrentStep(h)` | Current step |
| `MCR_Zoom_...`, `MCR_Iris_...` | Same three functions for zoom and iris |
| `int MCR_IRC_SetState(h, int state)` | `1` = visible (IR-cut), `2` = clear. Returns the new state, or `0` on error |

## Examples

### C

```c
#include <stdio.h>
#include "TheiaMCR_C.h"

int main(void) {
    MCRControlHandle mcr = MCR_Create("COM4");
    if (!MCR_IsInitialized(mcr)) {
        fprintf(stderr, "No MCR board found\n");
        MCR_Destroy(mcr);
        return 1;
    }
    char fw[32], sn[32];
    MCR_ReadFWRevision(mcr, fw, sizeof fw);
    MCR_ReadBoardSN(mcr, sn, sizeof sn);
    printf("Firmware %s, board %s\n", fw, sn);

    /* TL1250 lens: initialize and home, then move */
    if (MCR_FocusInit(mcr, 8390, 7959, 1, 0, -1) && MCR_IRCInit(mcr)) {
        MCR_Focus_MoveAbs(mcr, 4000, 0);
        printf("Focus at step %d\n", MCR_Focus_GetCurrentStep(mcr));
        MCR_IRC_SetState(mcr, 1);
    }

    MCR_Destroy(mcr);
    return 0;
}
```

### Python (ctypes)

```python
import ctypes

lib = ctypes.CDLL("./TheiaMCR_C.dll")       # "./libTheiaMCR_C.so" on Linux
lib.MCR_Create.restype = ctypes.c_void_p
lib.MCR_Create.argtypes = [ctypes.c_char_p]
lib.MCR_IsInitialized.argtypes = [ctypes.c_void_p]
lib.MCR_ReadFWRevision.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
lib.MCR_FocusInit.argtypes = [ctypes.c_void_p] + [ctypes.c_int] * 5
lib.MCR_Focus_MoveAbs.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
lib.MCR_Destroy.argtypes = [ctypes.c_void_p]

mcr = lib.MCR_Create(b"COM4")
if lib.MCR_IsInitialized(mcr):
    buf = ctypes.create_string_buffer(32)
    lib.MCR_ReadFWRevision(mcr, buf, len(buf))
    print("Firmware", buf.value.decode())
    if lib.MCR_FocusInit(mcr, 8390, 7959, 1, 0, -1):   # TL1250 focus, home now
        lib.MCR_Focus_MoveAbs(mcr, 4000, 0)
lib.MCR_Destroy(mcr)
```

> [!TIP]
> For Python, the [TheiaMCR package](https://github.com/cliquot22/TheiaMCR) (`pip install TheiaMCR`) is simpler and has the full API.
