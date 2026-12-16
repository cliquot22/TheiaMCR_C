These functions read board information, set motor speeds and limits, read and write the motor setup in the board EEPROM, and check the connection.

**On this page:** [readFWRevision](#readfwrevision) · [readBoardSN](#readboardsn) · [checkBoardCommunication](#checkboardcommunication) · [setMotorSpeed](#setmotorspeed) · [setHomingSpeed](#sethomingspeed) · [setRespectLimits](#setrespectlimits) · [readMotorSetup](#readmotorsetup) · [writeMotorSetup](#writemotorsetup) · [Constants](#constants)

---

## Board functions

Called on the `MCRControl` object.

### readFWRevision

```cpp
std::string readFWRevision();
```

Returns the board firmware revision, e.g. `"5.3.1.0.0"`. Each part is one hex digit (revision 5.10.1 is `"5.A.1.0.0"`). Returns `""` if the board isn't initialized or doesn't reply.

### readBoardSN

```cpp
std::string readBoardSN();
```

Returns the board serial number, e.g. `"055-001234"`. Returns `""` if the board isn't initialized or doesn't reply.

```cpp
std::cout << "FW " << MCR.readFWRevision() << ", SN " << MCR.readBoardSN() << "\n";
```

### checkBoardCommunication

```cpp
bool checkBoardCommunication();
```

Checks that the board still replies. If it doesn't, the library closes and reopens the serial port once and checks again. Returns `true` if the board replies.

A failed move calls this automatically. Call it yourself in long-running programs, for example after a USB cable was unplugged and plugged in again.

```cpp
if (!MCR.checkBoardCommunication()) {
    std::cerr << "Board not responding. Check the USB connection.\n";
} else {
    MCR.focus.home();    // position is unknown after a lost connection
}
```

---

## Motor settings

Called on a motor: `MCR.focus`, `MCR.zoom`, `MCR.iris` (and `MCR.IRC` where noted).

### setMotorSpeed

```cpp
int setMotorSpeed(int speed);
```

Sets `currentSpeed`, the speed used by moves that don't pass their own speed. It is kept in the library, not written to the board.

| Motor | Range (pps) | Default |
|---|---|---|
| focus, zoom | 200–2000 | 1200 |
| iris | 10–200 | 100 |

**Returns** `0` on success, `-1` if the speed is out of range or the motor is the IRC.

```cpp
MCR.focus.setMotorSpeed(800);
MCR.iris.setMotorSpeed(50);
```

### setHomingSpeed

```cpp
int setHomingSpeed(int speed);
```

Sets `homingSpeed`, the speed used by `home()`. Same ranges and return values as [setMotorSpeed](#setmotorspeed).

### setRespectLimits

```cpp
bool setRespectLimits(bool state);
```

Focus and zoom only. Turns the PI limit on or off:

| `state` | Effect |
|---|---|
| `true` (default) | The board stops the motor at the PI switch |
| `false` | The motor can travel past the PI switch, up to the hard stop |

> [!WARNING]
> This updates the limit-switch setting in the board EEPROM (it reads the motor setup and writes it back with only the stop flags changed). The setting stays after a power cycle until you change it again.

When moving past the PI, backlash correction is limited to the hard stop. Going past the hard stop makes `currentStep` wrong, so call `home()` to recover. `home()` turns the limit on for the homing move and restores your setting afterwards.

**Returns** `true` if the board confirmed the change. `false` for the iris and IRC, if the motor isn't initialized, or if the board didn't confirm.

```cpp
MCR.focus.setRespectLimits(false);
MCR.focus.moveRel(100);              // past the PI
MCR.focus.setRespectLimits(true);
MCR.focus.home();
```

### readMotorSetup

```cpp
std::tuple<bool, int, bool, bool, int, int, int, int> readMotorSetup();
```

Reads the motor setup stored in the board EEPROM.

| # | Name | Description |
|---|---|---|
| 0 | `success` | `true` if the board returned a valid reply |
| 1 | `motorType` | `0` = stepper, `1` = DC |
| 2 | `useWideFarStop` | Wide/far (low end) stop enabled |
| 3 | `useTeleNearStop` | Tele/near (high end) stop enabled |
| 4 | `maxSteps` | Maximum steps |
| 5 | `minSpeed` | Minimum speed (pps) |
| 6 | `maxSpeed` | Maximum speed (pps) |
| 7 | `error` | `0` on success |

If `success` is `false`, the numbers are `-1` and the flags are `false`.

```cpp
auto [ok, type, wideFar, teleNear, maxSteps, minSpeed, maxSpeed, err] = MCR.zoom.readMotorSetup();
if (ok)
    std::cout << "Zoom: " << maxSteps << " steps, " << minSpeed << "-" << maxSpeed << " pps\n";
```

### writeMotorSetup

```cpp
bool writeMotorSetup(bool useWideFarStop, bool useTeleNearStop, int maxSteps, int minSpeed, int maxSpeed);
```

> [!CAUTION]
> Writes the motor setup to the board EEPROM. It stays after a power cycle. Wrong values can stop the lens from moving correctly. Read the current setup with `readMotorSetup()` first, and only change what you need.

| Parameter | Description |
|---|---|
| `useWideFarStop` | Enable the wide/far (low end) stop |
| `useTeleNearStop` | Enable the tele/near (high end) stop |
| `maxSteps` | Maximum steps (1–65535) |
| `minSpeed` | Minimum speed in pps (1–65535) |
| `maxSpeed` | Maximum speed in pps (1–65535) |

**Returns** `true` if the board confirmed the write. `false` if the motor isn't initialized, a value is out of range, or the board didn't confirm.

---

## Constants

Defined in `TheiaMCR.h`, namespace `TheiaMCR`:

| Constant | Value | Meaning |
|---|---|---|
| `MCR_REVISION` | `"v.3.5.2"` | Library version |
| `MCR_FZ_MIN_SPEED` / `MCR_FZ_MAX_SPEED` | 200 / 2000 | Focus and zoom speed range (pps) |
| `MCR_IRIS_MIN_SPEED` / `MCR_IRIS_MAX_SPEED` | 10 / 200 | Iris speed range (pps) |
| `MCR_MAX_ABS_STEP` | 10000 | `moveAbs` target range 0 – this value |
| `MCR_MAX_REL_STEPS` | 10000 | `moveRel` range ± this value |
| `MCR_MIN_FW_MAJOR` | 5 | Oldest supported firmware major version |
