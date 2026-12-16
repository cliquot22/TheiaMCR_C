# Connect and initialize

Open the board, then initialize each motor you use. Initializing a motor moves it to its home position, so the library knows where it is. A motor that isn't initialized rejects every move.

## 1. Open the board

```cpp
#include "TheiaMCR.h"
#include <iostream>

int main() {
    TheiaMCR::MCRControl MCR("COM4");     // "/dev/ttyUSB0" on Linux
    if (!MCR.isInitialized()) {
        std::cerr << "No MCR board on COM4\n";
        return 1;
    }
    return 0;
}
```

The constructor opens the serial port and checks that an MCR board with firmware 5.x or later replies. If it doesn't, `isInitialized()` returns `false` and the port is released. The log says why (see [Troubleshooting](troubleshooting.md)).

Optional constructor arguments set up logging (see [Logging](logging.md)):

<!-- signature -->
```cpp
MCRControl(const std::string& portName, bool logFiles = true,
           bool moduleDebugLevel = false, bool communicationDebugLevel = false);
```

## 2. Initialize the motors

Use the step count and PI (home switch) position for your lens from the lens specification or [Lens parameters](../lens-parameters.md):

```cpp
// TL1250 lens
bool ok = MCR.focusInit(8390, 7959)    // steps, PI position; moves to the PI
       && MCR.zoomInit(3227, 3119)
       && MCR.irisInit(75)             // steps; moves to step 0
       && MCR.IRCInit();
if (!ok) std::cerr << "Motor initialization failed\n";
```

After `focusInit` and `zoomInit`, the motor is at its PI position (`currentStep == PIStep`). After `irisInit`, the iris is at step 0.

### Options

| Want to... | Call |
|---|---|
| Initialize without moving (you will call `home()` later) | `MCR.focusInit(8390, 7959, false)` |
| Home at a different speed | `MCR.focusInit(8390, 7959, true, 0, 800)` (800 pps) |
| Home again later | `MCR.focus.home()` |

```cpp
MCR.focusInit(8390, 7959, false);   // no move yet
// ... later ...
if (MCR.focus.home())
    std::cout << "Focus at PI step " << MCR.focus.currentStep << "\n";
```

## 3. Close

The destructor closes the port when `MCR` goes out of scope. To release the port earlier, call `MCR.close()`. After that, create a new `MCRControl` object to connect again.

## From C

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
    /* TL1250: steps, PI, move home now, accel (0), homing speed (-1 = default) */
    if (!MCR_FocusInit(mcr, 8390, 7959, 1, 0, -1) || !MCR_ZoomInit(mcr, 3227, 3119, 1, 0, -1) ||
        !MCR_IrisInit(mcr, 75, 1, -1) || !MCR_IRCInit(mcr)) {
        fprintf(stderr, "Motor initialization failed\n");
    }
    MCR_Destroy(mcr);
    return 0;
}
```

## See also

- [C++ API: MCRControl](../reference/cpp-api.md#mcrcontrol)
- [Move the motors](move-motors.md)
