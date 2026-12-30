# Hunter PC dongle firmware

Replacement firmware, written in C, for the PC/USB dongle of the Retro Fighters Hunter controller (BM-973). It replaces the official version of 2024-04-19 and was rewritten from it by reverse engineering.

> **Status: works on five real dongles, and was tried on a PC and on an original Xbox (2026-12-30).** The newest build works on all five (2026-12-31). Not tried on a real Switch or PlayStation 3. Long-term use is untested. Flashing is at your own risk.

What's different from the official firmware:

- **Sticks 1:1.** The official firmware stretches them by about 1.25 and adds a dead zone. In original Xbox mode they are corrected instead, see below. (The snapping to straight directions comes from the controller and stays.)
- **Left stick in Xbox 360 mode.** Fully up is 32767, like the other directions. The official firmware stops at 32512.
- **USB.** Wrong and unknown requests are refused, and nothing else happens. The official firmware carries some of them out anyway, and sends wrong bytes when asked for the HID descriptor separately.
- **Less input lag.** The PC is told to ask for input every 1 ms instead of every 8 or 10 (not in Switch mode).
- **No turbo.** The controller has no turbo button, but the official firmware uses one of its signals for LB and turbo at once.
- **Original Xbox mode**, which the official firmware of this dongle does not have.
- **You choose the mode**, with Home + A, B, X, Y or Start, [see below](#modes). The dongle starts in the mode you used last, or in Xbox 360 mode after flashing, and never changes it by itself. (Only the official firmware always starts as a Switch controller and then guesses from the host.)
- **Home in DirectInput mode.** It is only a button. In the official firmware each press also switches a "digital" layout on or off, in which the right stick presses the face buttons.
- **No GAME:PAD mode.** With the official firmware the dongle turns into a generic gamepad of that name when it is asked for the input with `GET_REPORT`, and stays that until it is replugged. Now such a request gets the current input in DirectInput, PS3 and original Xbox mode, and is refused in the others. No device that needs GAME:PAD is known.
- **Switch.** Data that the console writes can't overwrite other memory any more.
- **Its own USB names**, so you can see which firmware is on it, [see below](#modes).
- **Left out:** the radio test modes behind button combinations, and code that never ran.

What the dongle sends in the other modes, the buttons, rumble and the radio link behave the same.

All code is in `src`; nothing is taken from the official file any more. The dongle's bootloader stays, because `flash.py` never writes it. If you want, you can [replace that too](docs/bootloader.md). The USB descriptors and fixed answers in `src`, and the texts of the Switch mode, are copied from the official firmware. Those of the original Xbox mode, except the USB IDs, are from the firmware of the Hunter dongle for that console. A PC or console expects exactly those.

## Modes

To change the mode, hold two buttons on the controller for about a second. This works in every mode, and the controller's four lights show the new one:

| Buttons | Mode | Light |
|---|---|---|
| **Home + B** | Xbox 360, the best choice for most PC games | 1 |
| **Home + A** | DirectInput, a normal gamepad | 2 |
| **Home + Y** | Switch | 3 |
| **Home + X** | PS3 | 4 |
| **Home + Start** | original Xbox | 1 and 4 |

Nothing else may be pressed, except the d-pad. Home alone never changes the mode, however long it is held. The PC or console still sees the buttons, so a program that uses the same ones reacts too.

Home + A and B do the same as with our firmware for the Hunter dongle for the original Xbox. Home + X doesn't: there it chooses original Xbox mode. The lights don't show the player number any more.

**USB names:** the PC sees "Hunter PC dongle" with the mode in brackets, for example "Hunter PC dongle (360 mode)". Windows can show another name, for example "Xbox 360 Controller for Windows", which comes from its driver. In Switch mode the dongle calls itself "Pro Controller", as with the official firmware.

**Serial number:** in every mode except Switch, the dongle reports a USB serial number made from its chip's ID, so a PC can tell two dongles apart. The official firmware has the same one in every dongle, or none.

The dongle saves the mode and starts in it the next time, also on another device. After flashing it is Xbox 360. It doesn't recognise consoles by itself: choose the mode there, or on a PC before.

**Original Xbox:** you need an adapter from the controller port to USB. The dongle reports the USB IDs of a real Controller S (045E:0289). LB is White and RB is Black. Only in this mode, the sticks go further on the diagonals, because the corners fall short in many games, and the triggers surely reach both ends. A stick that stops short in one direction [can be corrected too](docs/calibration.md). Home alone does nothing there. Windows has no driver for these controllers, so on a PC the dongle seems dead in this mode. Hold Home + B to go back to Xbox 360 mode. An Xbox 360 console does not accept the dongle in any mode: it checks for a security chip.

## Quick start

You need Windows and [Python 3](https://www.python.org/downloads/). Unpack the release zip: the built firmware is in it, `build\hunter106.bin`, and so is [our bootloader](docs/bootloader.md), which you don't need.

1. Read [Flashing the dongle](docs/flashing.md) and plug the dongle in.
2. Open a terminal in this folder and write the firmware:

   ```powershell
   python flash.py
   ```

To build the firmware yourself, you also need SDCC 4.6.0 ([where to put it](docs/building.md)):

```powershell
python build.py
```

An updater made with `--updater` contains the official updater. Don't share that file.

| | |
|---|---|
| `src` | the firmware |
| `build.py` | builds it |
| `flash.py` | writes it to the dongle |
| `bootloader` | our own bootloader and its installer, optional |
| `build_bootloader.py` | builds them |
| `bootloader_check.py` | reads the bootloader of a dongle and saves it |
| `bootloader_install.py` | replaces it. **Can break the dongle for good** |
| `release.py` | makes the [release zip](docs/building.md#the-release-zip) |
| `docs` | [building](docs/building.md), [flashing](docs/flashing.md), [stick correction](docs/calibration.md), [changing the code](docs/changing-the-code.md), [the bootloader](docs/bootloader.md) |

This project isn't made or supported by Retro Fighters.

## Licence

The code is under [GPL-3.0](LICENSE). That doesn't cover the descriptors, fixed answers and Switch texts copied from the official firmware.
