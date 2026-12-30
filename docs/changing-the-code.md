# Changing the code

The chip is an 8051 type with 32 KB of flash. Its maker isn't known.

**Always try changes with a test build first:**

```powershell
python build.py --safety-net
```

```powershell
python flash.py build\hunter106_test.bin
```

A test build runs twice: right after flashing, and once more after replugging. The third time the dongle starts in update mode, also when the new code crashes, because that is decided by the very first instructions of the firmware. In an emulator, 400 deliberately broken builds all came back that way. On one real dongle it worked with a build that runs normally (2026-12-30); a crashing build was never tried there. If a build crashes, replug the dongle twice.

## What to watch out for

- `update_mode` in `main.c` is the only way back over USB on a build without the safety net. After a change that could affect it, run `flash.py` while a test build is running.
- C code goes to `0x4200`-`0x6FFF`, variables to internal RAM `0x20`-`0x5F` and external RAM `0x8200`-`0x86FF`. The compiler places them; `build.py` stops if something doesn't fit.
- The flash page `0x7C00`-`0x7DFF` holds the saved mode (`mode.c`). Its numbers are those of `MODE_...` in `hunter106.h`.
- The page before it, `0x7A00`-`0x7BFF`, holds the [stick correction](calibration.md) (`report.c`). `flash.py` leaves it alone, so firmware must not have anything there. From `0x7E00` on there may be nothing but the checksum: `flash.py calibration` erases that page.
- The start-up code (`start.c`) sets registers whose meaning is mostly unknown. Keep their values and order.
- `usb.c` runs in the USB interrupt. It must not share functions or variables of its own with the main program. Keep its `#pragma nooverlay`; the build checks it.
- SDCC 4.6.0 makes wrong code for `array[const + i]` with an 8-bit `i` when the sum passes 127. Use a pointer.
- Shared variables are listed once, in `hunter106.h` (`SHARED`). `start.c` sets all variables to 0 and nothing else gives them a value, so don't write `= 5` at a variable outside a function: use `start_values` in `main.c`.
- The button names (`BTN_...`, `EX_...`, `DPAD_...`) are in `hunter106.h`. What each USB mode sends for a button is in `report.c`, with the names of the bytes in `usb_reports.h`.
- `registers.h`, `usb_endpoint0.h` and `usb_descriptors.h` are also part of [our own bootloader](bootloader.md). After changing them, build it too and compare its sha256.
