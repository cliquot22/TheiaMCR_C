This page takes you from download to a moving lens.

## 1. Download

From the [latest release](https://github.com/cliquot22/TheiaMCR_C/releases/latest), download the package for your platform:

| File | Contents |
|---|---|
| `theiaMCR_C-v<version>-windows-x64.zip` | `include/`, `lib/TheiaMCR_C.dll` (signed) and `TheiaMCR_C.lib` |
| `theiaMCR_C-v<version>-linux-x64.zip` | `include/`, `lib/libTheiaMCR_C.so` |
| `theiaMCR_C-v<version>-source.zip` | Full source, to build it yourself |

### Verify the download (recommended)

```bash
# compare with SHA256SUMS.txt from the release
sha256sum theiaMCR_C-v<version>-linux-x64.zip

# build provenance (Linux and source packages)
gh attestation verify theiaMCR_C-v<version>-linux-x64.zip --repo cliquot22/TheiaMCR_C
```

On Windows, check the DLL signature: right-click `TheiaMCR_C.dll` → **Properties** → **Digital Signatures** (signer: Theia Technologies LLC), or run `Get-AuthenticodeSignature lib\TheiaMCR_C.dll` in PowerShell.

## 2. Add it to your project

### CMake

```cmake
set(THEIA_SDK_DIR "/path/to/theiaMCR_C")

target_include_directories(your_target PRIVATE "${THEIA_SDK_DIR}/include")
find_library(THEIA_MCR_LIB TheiaMCR_C HINTS "${THEIA_SDK_DIR}/lib")
target_link_libraries(your_target PRIVATE ${THEIA_MCR_LIB})
```

### Visual Studio

1. **C/C++ → General → Additional Include Directories**: add `include\`
2. **Linker → General → Additional Library Directories**: add `lib\`
3. **Linker → Input → Additional Dependencies**: add `TheiaMCR_C.lib`
4. Copy `TheiaMCR_C.dll` next to your `.exe`

### Build from source

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Add `-DBUILD_EXAMPLES=ON` to build the example program `Example_3.5`.

## 3. Find the serial port

| OS | Typical name | How to find it |
|---|---|---|
| Windows | `COM3`, `COM4`, ... | Device Manager → **Ports (COM & LPT)** |
| Linux | `/dev/ttyUSB0`, `/dev/ttyACM0` | `ls /dev/ttyUSB* /dev/ttyACM*` after plugging in the board |

> [!NOTE]
> On Linux, your user needs access to the port. Add it to the `dialout` group (`sudo usermod -aG dialout $USER`), then log out and back in.

## 4. First program

```cpp
#include "TheiaMCR.h"
#include <iostream>

int main() {
    TheiaMCR::MCRControl MCR("COM4");           // "/dev/ttyUSB0" on Linux
    if (!MCR.isInitialized()) {
        std::cerr << "No MCR board found. Check the port and the USB cable.\n";
        return 1;
    }
    std::cout << "Firmware " << MCR.readFWRevision()
              << ", board " << MCR.readBoardSN() << "\n";

    // Initialize the motors (TL1250 lens). Focus and zoom move to their home position.
    if (!MCR.focusInit(8390, 7959) || !MCR.zoomInit(3227, 3119) ||
        !MCR.irisInit(75) || !MCR.IRCInit()) {
        std::cerr << "Motor initialization failed\n";
        return 1;
    }

    MCR.focus.moveAbs(4000);      // focus to step 4000
    MCR.zoom.moveRel(-500);       // zoom 500 steps toward the PI
    MCR.iris.moveAbs(40);         // iris to step 40
    MCR.IRC.state(1);             // visible (IR-cut) filter

    std::cout << "Focus at step " << MCR.focus.currentStep << "\n";
    return 0;                     // the destructor closes the port
}
```

Each move function waits until the board reports that the move is done, so you don't need delays between moves.

## Next steps

- [Initialization functions](Initialization-functions): the parameters for your lens
- [Motor movement functions](Motor-movement-functions): how `moveAbs`, `moveRel` and backlash correction work
- [Logging and troubleshooting](Logging-and-troubleshooting): when something doesn't move
