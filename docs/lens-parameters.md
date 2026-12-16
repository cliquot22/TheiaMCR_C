# Lens parameters

The motor init functions need the lens's step counts and PI (home switch) positions. They are in the lens specification sheet.

| Lens | Cameras | focusInit(steps, pi) | zoomInit(steps, pi) | irisInit(steps) |
|---|---|---|---|---|
| TL1250 (-N) | TW60, TW90 | `focusInit(8390, 7959)` | `zoomInit(3227, 3119)` | `irisInit(75)` |
| TL410 (-R) | TW50, TW80 | `focusInit(9353, 8652)` | `zoomInit(4073, 154)` | `irisInit(75)` |

From C: `MCR_FocusInit(h, steps, pi, 1, 0, -1)`, `MCR_ZoomInit(h, steps, pi, 1, 0, -1)`, `MCR_IrisInit(h, steps, 1, -1)`.

## What the numbers mean

```text
step 0                         PIStep                      maxSteps
  |-----------------------------|------------------------------|
hard stop                   PI switch                      hard stop
```

- `steps` (`maxSteps`): the full range of travel, hard stop to hard stop.
- `pi` (`PIStep`): where the photo interrupter (home switch) is. After homing, `currentStep` is set to this value.
- `PISide`: worked out from the two numbers. `1` if the PI is nearer the high end (TL1250 zoom), `-1` if it is nearer step 0 (TL410 zoom).

Hitting a hard stop makes `currentStep` wrong. Call `home()` to recover.

For a lens not in this table, use the numbers from its specification sheet, or contact [Theia Technologies](https://www.theiatech.com).
