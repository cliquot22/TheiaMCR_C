# Move the motors

Focus, zoom and iris move by step number. Initialize the motor first (see [Connect and initialize](connect-and-initialize.md)).

## Absolute move: go to a step

```cpp
MCR.focus.moveAbs(4000);          // focus to step 4000
MCR.zoom.moveAbs(1500, 800);      // zoom to step 1500 at 800 pps
MCR.iris.moveAbs(40);             // iris to step 40
```

Focus and zoom seek the PI home switch first and then move to the target. The iris moves to its end stop first. Either way, the result is the same position whatever the starting point. This is the most repeatable move.

## Relative move: move by a number of steps

```cpp
MCR.focus.moveRel(500);            // 500 steps one way
MCR.focus.moveRel(-500);           // 500 steps the other way
MCR.zoom.moveRel(-200, 0, false);  // current speed, no backlash correction
```

The sign sets the direction. `moveRel(0)` does nothing and returns `true`.

**Backlash correction** is on by default. When focus or zoom moves toward the PI, it overshoots the target by up to 60 steps and comes back, so every position is reached from the same direction. Moves away from the PI, and iris moves, go straight to the target.

## Check the result

Every move returns `true` when the board reports the move is done, and then `currentStep` is updated:

```cpp
if (MCR.focus.moveAbs(4000)) {
    std::cout << "Focus at " << MCR.focus.currentStep << "\n";
} else {
    MCR.focus.home();              // position unknown after a failed move
}
```

A move returns `false` if the motor isn't initialized, a value is out of range (nothing is sent), or the board reports a failed move or doesn't reply. After a failed move the library checks the connection but doesn't repeat the move. Call `home()` before moving again.

## Ranges

| Value | Focus / zoom | Iris |
|---|---|---|
| `moveAbs` step | 0 – 10000 (keep within 0 – `maxSteps` for the lens) | same |
| `moveRel` steps | −10000 – +10000 | same |
| `speed` (pps), `0` = current speed | 200 – 2000 (default 1200) | 10 – 200 (default 100) |

Each move waits until the motor stops, so moves are sequential. To change the default speed, see [Motor settings](motor-settings.md).

## Hard stops and the PI limit

The motor travels from step 0 (hard stop) through `PIStep` to `maxSteps` (hard stop). By default the board stops focus and zoom at the PI switch. To use the range beyond it, see [Motor settings: PI limit](motor-settings.md#pi-limit). Hitting a hard stop makes `currentStep` wrong. Call `home()` to recover.

## From C

```c
#include "TheiaMCR_C.h"

void move_example(MCRControlHandle mcr) {
    MCR_Focus_MoveAbs(mcr, 4000, 0);          /* 0 = current speed */
    MCR_Zoom_MoveRel(mcr, -200, 0);           /* with backlash correction */
    MCR_Iris_MoveAbs(mcr, 40, 0);
    int step = MCR_Focus_GetCurrentStep(mcr);
    (void)step;
}
```

## See also

- [C++ API: Motor](../reference/cpp-api.md#motor)
