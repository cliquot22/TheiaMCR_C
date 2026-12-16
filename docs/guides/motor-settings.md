# Motor settings

Most programs don't need these. They change speeds, the PI limit, or the motor setup stored on the board.

## Speed

```cpp
MCR.focus.setMotorSpeed(800);     // default speed for focus moves
MCR.focus.setHomingSpeed(600);    // speed for home()
MCR.iris.setMotorSpeed(50);
```

| Motor | Range (pps) | Default |
|---|---|---|
| focus, zoom | 200 – 2000 | 1200 |
| iris | 10 – 200 | 100 |

Both return `0` on success and `-1` if the speed is out of range. The speed is kept in the library, not on the board. You can also give a speed to a single move: `MCR.focus.moveAbs(4000, 800)`.

## PI limit

By default the board stops focus and zoom at the PI home switch. To reach the part of the range beyond it, turn the limit off:

```cpp
MCR.focus.setRespectLimits(false);   // allow travel past the PI
MCR.focus.moveRel(100);
MCR.focus.setRespectLimits(true);
MCR.focus.home();
```

> [!WARNING]
> `setRespectLimits()` updates the limit-switch setting in the board EEPROM. It stays after a power cycle until you change it again.

With the limit off, the motor can reach the hard stops. Going past a hard stop makes `currentStep` wrong, so call `home()` to recover. `home()` turns the limit on for the homing move and restores your setting afterwards.

## Board EEPROM motor setup

Each motor's type, limit stops, step count and speed range are stored on the board:

```cpp
auto [ok, type, wideFar, teleNear, maxSteps, minSpeed, maxSpeed, err] = MCR.zoom.readMotorSetup();
if (ok)
    std::cout << "Zoom: " << maxSteps << " steps, " << minSpeed << "-" << maxSpeed << " pps\n";
```

| Field | Description |
|---|---|
| `ok` | `true` if the board returned a valid reply |
| `type` | `0` stepper, `1` DC |
| `wideFar` / `teleNear` | Low-end / high-end limit stop enabled |
| `maxSteps`, `minSpeed`, `maxSpeed` | Values stored on the board |
| `err` | `0` on success |

> [!CAUTION]
> `writeMotorSetup()` writes the board EEPROM, and the values stay after a power cycle. Wrong values can stop the lens moving correctly. Read the setup first and only change what you need.

```cpp
auto [ok, type, wideFar, teleNear, maxSteps, minSpeed, maxSpeed, err] = MCR.zoom.readMotorSetup();
if (ok)
    MCR.zoom.writeMotorSetup(wideFar, teleNear, maxSteps, minSpeed, 1500);   // change only maxSpeed
```

## See also

- [C++ API: Motor](../reference/cpp-api.md#motor)
