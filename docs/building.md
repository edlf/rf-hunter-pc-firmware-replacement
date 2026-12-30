# Building the firmware

You need:

1. [Python 3](https://www.python.org/downloads/).
2. [SDCC](https://sdcc.sourceforge.net/) **4.6.0**. Other versions are refused, because nobody has tested the result.

`build.py` looks for SDCC in `toolchain\<any name>\bin` here or next to this folder, then in `C:\Program Files\SDCC`, then on the PATH. For another place use `--sdcc FOLDER`.

If you unpack the SDCC installer instead of running it, copy `bin\cc1` to `libexec\sdcc\x86_64-w64-mingw32\12.1.0\cc1.exe`. Otherwise it says "cannot execute 'cc1'".

```powershell
python build.py
```

The result is the image `build\hunter106.bin` (32,768 bytes). Its first 0xA00 bytes are empty: that is the bootloader, which `flash.py` never writes. [Our own bootloader](bootloader.md) is built separately. An unchanged build has this sha256:

```
396e94d1d738741e26c1f099ba111633a544b38f39d7728004861e60e1d69698
```

## Options

| Option | What it does |
|---|---|
| `--updater FILE` | also makes `hunter106_updater.exe`: a copy of the official updater `USB Dongle Firmware - BM-973(MY-X19)-2024-0419` with this firmware in it. Any other version is refused. |
| `--safety-net` | a test build, see [Changing the code](changing-the-code.md) |

## The release zip

```powershell
python release.py
```

This makes `release\hunter-pc-dongle-firmware.zip`, with the project's files and the built firmware and bootloader. It needs git, and builds everything from a copy of the files that go into the zip.
