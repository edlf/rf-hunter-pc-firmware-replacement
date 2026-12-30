# Replacing the bootloader

The bootloader is the first part of the dongle's flash (`0x0000`-`0x09FF`). It starts the firmware, and in update mode it writes a new one. The firmware works with the official bootloader, so **you don't need this**.

> **This can break the dongle for good.** It has worked on five of five real dongles (2026-12-31). If the dongle loses power while the first page is replaced, it may never start again, and there is no way back over USB.

## What ours does better

- It refuses to erase or overwrite itself. The official one would do it when asked.
- It checks almost all of the firmware at every start, not only the first 256 bytes. If something is wrong, it goes into update mode.
- It can read the flash back. The tools here use that only for the bootloader itself and for the [stick correction](calibration.md).
- It has a name, `Hunter PC dongle boot 1`, as USB string 2.
- It can go into update mode after 5 starts that the firmware didn't confirm. The firmware doesn't use this yet, so for now it does nothing.

`flash.py` works with it as before. The official updater was not tried with it.

## Building it

**Skip this step if you downloaded a release:** everything is built already, in the `build` folder. Otherwise you need SDCC, as for [the firmware](building.md).

```powershell
python build.py
```

```powershell
python build_bootloader.py
```

This makes three images in `build\bootloader`. `installer.bin` and `check.bin` are programs that run in the place of the firmware. `bootloader.bin` is only for comparing, don't flash it. The sha256 of an unchanged `bootloader.bin`:

```
4330a1f85a08eb2f13c5691069e19c163e08b51a69d580eeac6ded05dddd1628
```

## Checking first

Plug in only the PC dongle, running its normal firmware.

```powershell
python bootloader_check.py
```

This reads the dongle's bootloader, saves it in the folder `backup`, and tells you whether it is the official one that we know. It doesn't change the bootloader, but it replaces the firmware. Write that again afterwards with `python flash.py`; type `PC` when it asks.

With `--write-test` it also clears two unused bytes in the bootloader, to see whether the chip allows writing there. That can't be undone, but the bootloader doesn't use them.

The saved file is a copy of the official bootloader, so don't share it.

## Installing it

Plug the dongle straight into the PC. **Don't unplug it until the tool says `Done`.**

```powershell
python bootloader_install.py
```

For another image than `build\hunter106.bin`, add its name. The tool asks first. Then it:

1. reads the old bootloader. If it isn't the official one that we know, it stops and replaces nothing.
2. runs the installer, which replaces the bootloader in some seconds.
3. reads the new one back, compares every byte, and writes the firmware.

If it stops with an error, leave the dongle plugged in and read the message: mostly it says what to do. Running the tool again goes on where it stopped if the new bootloader is already there.

## What can go wrong

All this was tested in an emulator, not on a real dongle:

- **Losing power** between two flash commands: 1,185 moments tried, none lost the dongle, because the installer goes on at the next start. In the middle of a command, with random contents in the flash afterwards: 1,077 tried, 2 lost it. Both were in the first page, while it was erased or its first byte was written.
- **A page that can't be erased:** the installer puts the old bootloader back. If power fails during that too, the dongle can be lost.
- **A page that can be erased but not written:** the dongle is lost, or its bootloader is damaged.

There is no tool to put the official bootloader back.
