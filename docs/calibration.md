# Sticks that stop short

On some controllers a stick doesn't reach the edge in one direction, so you never get full speed there. In original Xbox mode the firmware can correct that. The other modes always send the sticks as they are.

## The file

Write the correction in a file `calibration.txt` in the main folder: 8 numbers, for left, right, up and down of the left stick, then of the right one. 128 is no change, 141 is 10 % more, and 192 (50 % more) is the most.

```
STICK_SCALE=128,141,128,128,128,128,134,128
```

This project has no tool to measure it. `calibrate.py` of our firmware for the Hunter dongle for the original Xbox does that, and writes the same file. It needs that dongle.

The correction fits only the controller that was measured, whatever dongle it uses.

## Putting it on the dongle

The dongle must run this firmware, not be in update mode. Best choose Xbox 360 mode first (Home + B), because Windows has trouble with the original Xbox mode.

```powershell
python flash.py calibration
```

It asks before it writes. The firmware and the saved mode stay as they are. To see which correction the dongle uses:

```powershell
python flash.py --status
```

To remove it:

```powershell
python flash.py calibration none
```

**Interrupted?** Replug the dongle. It starts in update mode. Write the firmware with `python flash.py`, then the correction again.

## Updates keep it

The correction isn't part of the firmware image. It has a flash page of its own, `0x7A00`: the text `STICKCAL`, then the 8 numbers. When `flash.py` writes this firmware, it leaves that page alone. When it writes the official firmware, it erases the correction too. An updater probably does the same (not tried).

> **Status:** writing, removing and keeping it over an update worked on one real dongle (2026-12-31), with [our own bootloader](bootloader.md). With the official one it was only tested in an emulator. How the sticks then behave on a real Xbox was not tried with this version.
