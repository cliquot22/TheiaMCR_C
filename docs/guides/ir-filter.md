# Switch the IR filter

The IR-cut filter (IRC) switches between a visible-light (IR-cut) filter for daytime and a clear filter for night or IR illumination.

```cpp
MCR.IRCInit();      // once, after opening the board

MCR.IRC.state(1);   // day: visible (IR-cut) filter
MCR.IRC.state(2);   // night: clear filter
```

| `state` | Filter |
|---|---|
| `1` | Visible (IR-cut) filter |
| `2` | Clear filter (full spectrum) |

Some lens models have other filters in these positions. See the lens specification.

`state()` returns the new state (`1` or `2`), or `0` if the IRC isn't initialized, the value isn't 1 or 2, or the board reported a failure:

```cpp
if (MCR.IRC.state(2) != 2)
    std::cerr << "IR filter switch failed\n";
```

The IRC is a DC motor driven for 50 ms in one direction or the other. It has no step position, so `home()`, `moveAbs()` and `moveRel()` don't apply to it.

## From C

```c
#include "TheiaMCR_C.h"

void ir_example(MCRControlHandle mcr) {
    MCR_IRCInit(mcr);
    MCR_IRC_SetState(mcr, 1);   /* visible (IR-cut) */
    MCR_IRC_SetState(mcr, 2);   /* clear */
}
```
