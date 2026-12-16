# Troubleshooting

Start by reading the log (see [Logging](logging.md)). Most problems are named there.

| Symptom | Likely cause | What to do |
|---|---|---|
| `isInitialized()` is `false`, log says *Failed to open serial port* | Wrong port name, port in use, or no permission | Check the port name ([Getting started](../getting-started.md#3-find-the-serial-port)). Close other programs using it. Only one `MCRControl` per port is allowed. On Linux, add your user to `dialout` |
| Log says *No MCR board reply* | Board not powered, or another device on the port | Check power and the USB cable, and confirm it's the MCR's port |
| Log says *firmware ... not supported* | Board firmware older than 5.x | Contact Theia for a firmware update |
| Every move returns `false`, log says *not initialized* | The motor's init function wasn't called or failed | Call `focusInit` etc. and check the return value |
| Move returns `false`, log says *outside range* | Step or speed out of range | See [Move the motors: Ranges](move-motors.md#ranges) |
| Move returns `false`, log says *move command failed* | Board reported a failed move or didn't reply | Check the lens cable. Call `home()` before moving again |
| Position is off after many moves | Motor hit a hard stop, or the PI limit was off | Call `home()`. Keep the PI limit on unless you need the full range |
| Everything fails after the USB cable was unplugged | Port was lost | See below |

## Reconnect after a USB disconnect

```cpp
if (!MCR.checkBoardCommunication()) {
    std::cerr << "Board not responding. Check the USB connection.\n";
} else {
    MCR.focus.home();     // the position is unknown after a lost connection
    MCR.zoom.home();
    MCR.iris.home();
}
```

`checkBoardCommunication()` checks that the board replies. If it doesn't, it reopens the serial port once and checks again. A failed move calls it automatically. If it still fails, create a new `MCRControl` object once the board is back.

## Reporting a problem

Run with `communicationDebugLevel` on (`TheiaMCR::MCRControl MCR("COM4", true, false, true);`) and include the log file. It shows every byte sent to and received from the board. Report it on the [issue tracker](https://github.com/cliquot22/TheiaMCR_C/issues), or report security problems as described in the [security policy](../../SECURITY.md).

## Thread safety

The library is **not thread-safe**, as is usual for C++ libraries:

- Use each `MCRControl` object (or C handle) and its motors from one thread at a time. If several threads need it, serialize the calls, for example with one control thread or a mutex.
- Different `MCRControl` objects on different ports may be used from different threads.
- `setLogLevel()` and `closeLogFiles()` affect all objects. Call them from one thread.
