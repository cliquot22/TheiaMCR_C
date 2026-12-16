Move functions are called on a motor: `MCR.focus`, `MCR.zoom` or `MCR.iris`. The IRC filter has its own `state()` function.

**On this page:** [How moves work](#how-moves-work) · [home](#home) · [moveAbs](#moveabs) · [moveRel](#moverel) · [IRC.state](#ircstate)

| Function | focus / zoom | iris | IRC |
|---|:-:|:-:|:-:|
| `home()` | ✓ | ✓ | |
| `moveAbs(step, speed)` | ✓ | ✓ | |
| `moveRel(steps, speed, correctForBL)` | ✓ | ✓ | |
| `state(newState)` | | | ✓ |

---

## How moves work

- **Blocking:** each function sends the command and waits until the board reports that the move is done.
- **Success check:** a move succeeds only if the board replies "move done" (`74 00 0D`). Only then is `currentStep` updated.
- **Failed moves:** if the board replies "move failed", sends something else, or doesn't reply, the function returns `false` and logs an error. The library then checks the connection (see [`checkBoardCommunication`](Information-and-setting-functions#checkboardcommunication)) but doesn't repeat the move. The motor position is unknown after a failed move, so call `home()` before moving again.
- **Input checks:** inputs are checked before anything is sent. An out-of-range value is rejected with a warning and the motor doesn't move.
- **Speed:** the optional `speed` argument is in pulses per second. `0` (the default) uses the motor's current speed. Allowed ranges are 200–2000 pps for focus and zoom, and 10–200 pps for the iris.

---

## home

```cpp
bool home();
```

Moves the motor to its home position and sets `currentStep` to `PIStep` (or 0 for the iris).

- **Focus and zoom:** the motor seeks the PI switch. If it is already past the PI, it first backs away so it approaches the switch from the correct side.
- **PI limit:** if `respectLimits` is off, it is switched on for the homing move and switched off again afterwards.
- **Iris:** the iris has no PI switch. It moves to its end stop at step 0.
- **Speed:** homing uses `homingSpeed`.

**Returns** `true` on success. `false` if the motor isn't initialized, it's the IRC, or the move failed.

```cpp
if (MCR.focus.home())
    std::cout << "Focus at PI step " << MCR.focus.currentStep << "\n";
```

## moveAbs

```cpp
bool moveAbs(int step, int speed = 0);
```

Moves to an absolute step number. Focus and zoom first seek the PI switch and then move the required distance from it. The iris moves to its end stop first. Either way, the final position doesn't depend on where the motor started.

| Parameter | Default | Description |
|---|---|---|
| `step` | | Target step, 0–10000. Keep it within 0–`maxSteps` for your lens |
| `speed` | `0` | Speed in pps. `0` uses `currentSpeed` |

**Returns** `true` on success. `false` if the motor isn't initialized, it's the IRC, a parameter is out of range, or the move failed.

```cpp
MCR.focus.moveAbs(4000);         // current speed
MCR.zoom.moveAbs(1500, 800);     // 800 pps
```

## moveRel

```cpp
bool moveRel(int steps, int speed = 0, bool correctForBL = true);
```

Moves by a number of steps from the current position.

| Parameter | Default | Description |
|---|---|---|
| `steps` | | Steps to move, −10000 to +10000. The sign sets the direction. `0` is no move and returns `true` |
| `speed` | `0` | Speed in pps. `0` uses `currentSpeed` |
| `correctForBL` | `true` | Backlash correction for focus and zoom (see below) |

**Backlash correction:** when focus or zoom moves **toward** the PI, it overshoots the target by up to 60 steps and comes back, so every position is reached from the same direction. Moves away from the PI, and iris moves, go straight to the target.

**Range:** with `respectLimits` on, the board stops the motor at the PI switch. With it off, the motor can travel to the hard stops. Going past a hard stop makes `currentStep` wrong, so call `home()` to recover.

**Returns** `true` on success. `false` if the motor isn't initialized, it's the IRC, a parameter is out of range, or the move failed.

```cpp
MCR.focus.moveRel(500);              // with backlash correction
MCR.zoom.moveRel(-200, 0, false);    // no backlash correction
```

## IRC.state

```cpp
int state(int newState);
```

Switches the IR-cut filter. The IRC motor is a DC motor that is driven for a fixed time (50 ms) in one direction or the other.

| `newState` | Filter |
|---|---|
| `1` | Visible (IR-cut) filter |
| `2` | Clear filter (full spectrum) |

Some lens models have other filters in these positions. See the lens specification.

**Returns** the new state (`1` or `2`) on success, or `0` if the IRC isn't initialized, `newState` is out of range, it was called on another motor, or the move failed.

```cpp
MCR.IRC.state(1);   // day: IR-cut
MCR.IRC.state(2);   // night: clear
```
