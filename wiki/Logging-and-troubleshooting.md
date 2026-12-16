**On this page:** [Logging](#logging) · [Troubleshooting](#troubleshooting) · [Thread safety](#thread-safety)

## Logging

The library logs with [spdlog](https://github.com/gabime/spdlog) to its own logger named `TheiaMCR`. It doesn't change your program's default spdlog logger.

| Output | Details |
|---|---|
| Console | Always on (standard output): `[12:00:00.000] [ info] TheiaMCR: message` |
| Log file | When `logFiles` is `true` (the default): `TheiaMCR.log`, rotated at 2 MB, 5 old files kept |

The log file is in this folder:

| OS | Folder |
|---|---|
| Windows | `%LOCALAPPDATA%\TheiaMCR\log` |
| Linux | `~/.local/share/TheiaMCR/log` |

If the log file can't be created, an error is logged and the library carries on without it.

### Log level

| Level | Number | Shows |
|---|---|---|
| off | 0 | Nothing |
| error | 1 | Failed moves, lost connection |
| warn | 2 | Rejected inputs, uninitialized motors |
| info | 3 | Connection, initialization (the default) |
| debug | 4 | Every move and its result |
| trace | 5 | Every command and reply byte |

```cpp
TheiaMCR::MCRControl MCR("COM4", true, true);   // start at debug level
TheiaMCR::MCRControl::setLogLevel(2);            // later: warnings and errors only
MCR.closeLogFiles();                             // stop writing the log file; the console continues
```

From C: `MCR_SetLogLevel(level)`. The level and `closeLogFiles()` apply to all `MCRControl` objects in the program.

### Use your own sink

```cpp
#include <spdlog/spdlog.h>
#include <spdlog/sinks/basic_file_sink.h>

TheiaMCR::MCRControl MCR("COM4");                 // creates the logger
if (auto log = spdlog::get("TheiaMCR"))
    log->sinks().push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>("my_app.log"));
```

### Privacy

Messages at info level and above don't contain the user name or local paths. The log file path is only logged at debug level.

---

## Troubleshooting

| Symptom | Likely cause | What to do |
|---|---|---|
| `isInitialized()` is `false`, log says *Failed to open serial port* | Wrong port name, port in use, or no permission | Check the port name (see [Getting started](Getting-started#3-find-the-serial-port)). Close other programs using it. Only one `MCRControl` per port is allowed. On Linux, add your user to `dialout` |
| Log says *No MCR board reply* | Board not powered, wrong device on the port | Check power and the USB cable, and confirm it's the MCR's port |
| Log says *firmware ... not supported* | Board firmware older than 5.x | Contact Theia for a firmware update |
| Every move returns `false`, log says *not initialized* | The motor's `...Init()` wasn't called or failed | Call `focusInit` etc. and check their return value |
| Move returns `false`, log says *outside range* | Step or speed out of range | See the ranges in [Motor movement functions](Motor-movement-functions#how-moves-work) |
| Move returns `false`, log says *move command failed* | Board reported a failed move or didn't reply | Check the lens cable. Call `home()` before moving again |
| Position drifts or is off after many moves | Motor hit a hard stop, or the limit was off | Call `home()`. Keep `respectLimits` on unless you need the full range |
| Works, then stops after the USB cable was unplugged | Port was lost | Call `checkBoardCommunication()`. If that fails, create a new `MCRControl` object. Then `home()` |

> [!TIP]
> To report a problem, run with `communicationDebugLevel = true` and include the log. It shows every byte sent to and received from the board.

---

## Thread safety

The library is **not thread-safe**, as is usual for C++ libraries:

- **Objects:** use each `MCRControl` object (or C handle) and its motors from one thread at a time. If several threads need it, serialize the calls, for example with one control thread or a mutex.
- **Several boards:** different `MCRControl` objects on different ports may be used from different threads.
- **Logging settings:** `setLogLevel()` and `closeLogFiles()` affect all objects. Call them from one thread.
