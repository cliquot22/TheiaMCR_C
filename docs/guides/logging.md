# Logging

The library logs with [spdlog](https://github.com/gabime/spdlog) to its own logger named `TheiaMCR`. It doesn't change your program's default spdlog logger.

| Output | Details |
|---|---|
| Console | Always on (standard output): `[12:00:00.000] [ info] TheiaMCR: message` |
| Log file | On by default: `TheiaMCR.log`, rotated at 2 MB, 5 old files kept |

| OS | Log file folder |
|---|---|
| Windows | `%LOCALAPPDATA%\TheiaMCR\log` |
| Linux | `~/.local/share/TheiaMCR/log` |

## Turn logging on or off

| Want to... | Do this |
|---|---|
| No log file | `TheiaMCR::MCRControl MCR("COM4", false);` |
| More detail from the start | `TheiaMCR::MCRControl MCR("COM4", true, true);` (debug level) |
| Every command and reply byte | `TheiaMCR::MCRControl MCR("COM4", true, false, true);` (trace level) |
| Change the level later | `TheiaMCR::MCRControl::setLogLevel(level);` |
| All output off (console and file) | `TheiaMCR::MCRControl::setLogLevel(0);` |
| Stop writing the log file, keep the console | `MCR.closeLogFiles();` |

```cpp
TheiaMCR::MCRControl::setLogLevel(2);   // warnings and errors only
MCR.closeLogFiles();                    // stop writing the file
```

The level and `closeLogFiles()` apply to all `MCRControl` objects in the program. From C: `MCR_SetLogLevel(level)`, and `MCR_CreateEx(port, logFiles, debug, trace)`.

## Log levels

| Level | Number | Shows |
|---|---|---|
| off | 0 | Nothing |
| error | 1 | Failed moves, lost connection |
| warn | 2 | Rejected inputs, uninitialized motors |
| info | 3 | Connection, initialization (the default) |
| debug | 4 | Every move and its result |
| trace | 5 | Every command and reply byte |

## Add your own output

The logger is registered with spdlog, so you can add a sink to it:

```cpp
#include <spdlog/spdlog.h>
#include <spdlog/sinks/basic_file_sink.h>

void add_sink() {
    if (auto log = spdlog::get("TheiaMCR"))      // after the first MCRControl was created
        log->sinks().push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>("my_app.log"));
}
```

## If the log file can't be created

An error is logged and the library carries on without the file.

## Privacy

Messages at info level and above don't contain the user name or local paths. The log file path is only logged at debug level.
