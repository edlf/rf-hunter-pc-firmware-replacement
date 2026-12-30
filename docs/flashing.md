# Flashing the dongle

> `flash.py` has worked on real dongles (2026-12-30). Repeating an interrupted write was only tested in an emulator that runs the dongle's own bootloader code.

## With flash.py

Windows and Python only, no driver needed. Close the official updater first: it would write to the dongle at the same time.

```powershell
python flash.py --status
```

This only looks for the dongle and changes nothing. Then write `build\hunter106.bin`:

```powershell
python flash.py
```

It asks before it writes. Don't unplug the dongle meanwhile. The dongle checks every byte it writes. At the end it restarts with the new firmware, and the tool waits until it shows up.

- **Another file:** `python flash.py FILE`, for an image (`.bin`) or for the firmware inside an updater (`.exe`). Files that aren't for this dongle are refused.
- **Interrupted?** Replug the dongle and run the same command again.
- **Only for the PC dongle (BM-973).** The tool writes nothing while it sees a Hunter dongle for the original Xbox, also when the PC dongle is plugged in too. Unplug that one first.
- **Update mode:** a dongle in update mode looks the same as other devices with a chip from the same maker, also as one variant of the Hunter dongle for the original Xbox. No check can tell them apart there, so you have to type `PC` to confirm. Plug in only the PC dongle.
- **Not found?** If lights 1 and 4 are on, the dongle is in original Xbox mode. `--status` finds it there too, but flashing from this mode was only simulated. If it fails, hold Home + B to go to Xbox 360 mode and try again. If the tool says that it doesn't answer, replug it.
- **Mode:** flashing sets it back to Xbox 360.
- **Stick correction:** it stays on the dongle, see [Sticks that stop short](calibration.md). Going back to the official firmware erases it.
- **No backup:** the official bootloader can't read the flash back. Ours can, but `flash.py` only uses that for the stick correction.

## With an updater

This needs the official updater: `python build.py --updater "PATH\TO\OFFICIAL UPDATER.exe"`. The resulting `build\hunter106_updater.exe` works like the official updater.

1. Plug the dongle in and open the updater.
2. Press START and wait until it's done. Don't unplug the dongle meanwhile.

**If the dongle is already in update mode** (after an interrupted write or a [test build](changing-the-code.md)), START gives "Device error!". Do this instead: unplug the dongle, open the updater, plug the dongle in. It starts by itself. If it doesn't, replug once more.

## Going back

Run the official updater, or let `flash.py` write the firmware in it:

```powershell
python flash.py "PATH\TO\OFFICIAL UPDATER.exe"
```

## The risk

`flash.py` never writes the bootloader, and an interrupted write can be repeated. But the way into update mode is a request that the running firmware answers. **If a complete image doesn't start, there may be no way back over USB.** So flash changed code only as a build with `--safety-net` first.
