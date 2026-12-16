# Board information

Read the board serial number and firmware revision, for example to record which board is in which camera:

```cpp
std::string fw = MCR.readFWRevision();   // e.g. "5.3.1.0.0"
std::string sn = MCR.readBoardSN();      // e.g. "055-001234"
if (fw.empty() || sn.empty())
    std::cerr << "Board did not reply\n";
std::cout << "Firmware " << fw << ", serial number " << sn << "\n";
```

Both return an empty string if the board isn't initialized or doesn't reply.

**Firmware revision format:** each part is one hex digit, so revision 5.10.1 is `"5.A.1.0.0"`. The library needs firmware 5.x or later (`TheiaMCR::MCR_MIN_FW_MAJOR`).

**Library version:** `TheiaMCR::MCR_REVISION`, e.g. `"v.3.5.2"`. It is also logged at info level when the board is opened.

```cpp
std::cout << "TheiaMCR_C " << TheiaMCR::MCR_REVISION << "\n";
```

## From C

```c
#include <stdio.h>
#include "TheiaMCR_C.h"

void info_example(MCRControlHandle mcr) {
    char fw[32], sn[32];
    if (MCR_ReadFWRevision(mcr, fw, sizeof fw) && MCR_ReadBoardSN(mcr, sn, sizeof sn))
        printf("Firmware %s, serial number %s\n", fw, sn);
}
```

The string is cut to fit the buffer and always NUL-terminated. On error the function returns `0` and the buffer holds `""`.
