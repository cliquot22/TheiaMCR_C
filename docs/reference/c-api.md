# C API reference

Header: `TheiaMCR_C.h`. Use it from C, or from any language that loads a shared library: LabVIEW, MATLAB, C#, Python `ctypes`.

| Platform | Library |
|---|---|
| Windows | `TheiaMCR_C.dll` (link `TheiaMCR_C.lib`) |
| Linux | `libTheiaMCR_C.so` |

**Conventions**

- **Handles:** `MCR_Create` returns a handle. Pass it to the other functions and free it with `MCR_Destroy`.
- **Return values:** `1` means success and `0` means error. A `NULL` handle returns `0`.
- **Exceptions:** C++ exceptions never cross this interface.
- **Strings:** they are cut to `maxLen − 1` characters and always NUL-terminated. On error, the buffer is set to `""`.
- **Threads:** not thread-safe. Use each handle from one thread at a time.

The functions behave like the [C++ API](cpp-api.md) functions they call.

## Connection

| Function | Description |
|---|---|
| `MCRControlHandle MCR_Create(const char* portName)` | Open the board (log file on, info level). `NULL` only if `portName` is `NULL` or allocation failed. Check `MCR_IsInitialized` |
| `MCRControlHandle MCR_CreateEx(const char* portName, int logFiles, int moduleDebugLevel, int communicationDebugLevel)` | Open with [logging options](../guides/logging.md) (non-zero = on) |
| `void MCR_Destroy(MCRControlHandle h)` | Close the port and free the handle |
| `int MCR_IsInitialized(MCRControlHandle h)` | `1` if the board is connected |
| `void MCR_SetLogLevel(int level)` | 0 off, 1 error, 2 warn, 3 info, 4 debug, 5 trace |

## Board information

| Function | Description |
|---|---|
| `int MCR_ReadFWRevision(h, char* buffer, int maxLen)` | Firmware revision, e.g. `"5.3.1.0.0"` |
| `int MCR_ReadBoardSN(h, char* buffer, int maxLen)` | Serial number, e.g. `"055-001234"` |

## Motor initialization

Initialize a motor before moving it. `move` non-zero means home now. `accel` is reserved: use `0`. `homingSpeed` `-1` means the default speed.

| Function | Description |
|---|---|
| `int MCR_FocusInit(h, int steps, int pi, int move, int accel, int homingSpeed)` | Focus ([Lens parameters](../lens-parameters.md)) |
| `int MCR_ZoomInit(h, int steps, int pi, int move, int accel, int homingSpeed)` | Zoom |
| `int MCR_IrisInit(h, int steps, int move, int homingSpeed)` | Iris |
| `int MCR_IRCInit(h)` | IR-cut filter |

## Motor movement

`speed` is in pps, and `0` uses the motor's current speed. After a failed move, home the motor.

| Function | Description |
|---|---|
| `int MCR_Focus_Home(h)` | Home (PI switch) |
| `int MCR_Focus_MoveAbs(h, int steps, int speed)` | Go to step 0 – 10000 |
| `int MCR_Focus_MoveRel(h, int steps, int speed)` | Move ±10000 steps, with backlash correction |
| `int MCR_Focus_GetCurrentStep(h)` | Current step |
| `MCR_Zoom_...`, `MCR_Iris_...` | The same four functions for zoom and iris (iris home is step 0) |
| `int MCR_IRC_SetState(h, int state)` | `1` visible (IR-cut), `2` clear. Returns the new state, or `0` |

## Example (C)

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

## Example (Python ctypes)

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
