# SPDX-License-Identifier: GPL-3.0-only
"""Flashes the Retro Fighters Hunter PC dongle (BM-973) over USB, without the official updater.

  python flash.py                  write build/hunter106.bin
  python flash.py IMAGE.bin        write another image
  python flash.py UPDATER.exe      write the firmware that is in an updater, for example
                                   the official one: this is the way back
  python flash.py calibration      put the stick correction in calibration.txt on the dongle
  python flash.py calibration FILE       the same with another file
  python flash.py calibration none       remove the correction from the dongle
  python flash.py --status         only look: is a dongle there? Changes nothing.

Windows only. Needs Python 3 and nothing else.

How it works
  Update mode: the firmware restarts into its bootloader when it is asked for USB
  string 255. If the dongle is in update mode already, the tool goes on from there.
  Bootloader (USB 2563:0059): 64-byte HID output reports, see Bootloader below. The
  dongle checks every byte it writes and refuses the packet if one is wrong. It cannot
  read its flash back, so there is no backup.
  Until the last packet the start-up checksum in the dongle is invalid. So after an
  interrupted write it always starts in update mode, and the write can be repeated.
  The bootloader (0x0000-0x09FF) is never written.
  Stick correction: it has a flash page of its own, which writing our firmware leaves alone.
  The firmware tells which one it uses when it is asked for USB string 5. Writing the
  official firmware erases it.
"""
import argparse
import csv
import ctypes
import hashlib
import io
import os
import re
import struct
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.abspath(__file__))
IMAGE = os.path.join(ROOT, 'build', 'hunter106.bin')
CALIBRATION = os.path.join(ROOT, 'calibration.txt')

SIZE = 0x8000
APP = 0x0A00            # the bootloader is everything below this
END = 0x7FFE            # the last two bytes are the checksum, which the dongle writes itself
PAGE = 512
CHUNK = 32
SUM_PAGE = 0x7E00       # of our firmware: only the checksum, and what our own bootloader notes there

# The stick correction (src/report.c): the mark, then left, right, up, down of the left stick, then of the right
# one, in 1/128
CORRECTION_PAGE, CORRECTION_MARK, CORRECTION_STRING = 0x7A00, b'STICKCAL', 5
NO_CORRECTION, MOST = [128] * 8, 192

BOOT = (0x2563, 0x0059)
OTHER_BOOT = (0x2563, 0x1818)       # another ShanWan bootloader, with other packets
# The Hunter dongle for the original Xbox (BM-618F) must never get this firmware. Its update mode is XBOX_BOOT, and
# its string 1 is one of these, in all modes. But one variant has the same bootloader as the PC dongle, BOOT: in
# update mode nothing can tell those two apart, so flash() asks.
XBOX_BOOT = (0x0918, 0x0601)
XBOX_IDS = [(0xFFFF, 0xFFFF), (0x045E, 0x0289)]
XBOX_DONGLE_IDS = XBOX_IDS + [(0x045E, 0x028E), (0x2563, 0x0575), (0x2563, 0x0068), (0x2563, 0x0526), (0x20BC, 0x5500)]
XBOX_DONGLE_MAKERS = ('MIC', 'PC/PS3/Android GamePad', 'PC/PS3/Android Gamepad', 'ShanWan    ',     # not 'ShanWan': that is the PC dongle
                      'Hunter Xbox open firmware')
# All modes of the dongle. The Switch and Xbox IDs belong to real controllers too,
# so a device also has to give the right version text (string 6).
MODES = {(0x057E, 0x2009): 'Switch', (0x045E, 0x028E): 'Xbox 360', (0x2563, 0x0575): 'PS3/DirectInput',
         (0x045E, 0x0289): 'original Xbox', (0xFFFF, 0xFFFF): 'original Xbox',      # the second: first version
         (0x20BC, 0x5500): 'GAME:PAD'}
VERSION = 'BM985ET51V112'

# How to recognise firmware for this dongle: the official start page, or the name that our own
# firmware has right after its start page. And where the official updater has its image.
MARK_AT, MARK = 0x0B00, b'Hunter PC dongle BM-973'
IN_UPDATER = 0xE6DB8
START_PAGE = '72ed551af2efdae73c9c9c2ac21a020d9cc4b8e2ce4fddbb575caa0761f5c512'
OFFICIAL = '457e8e5503b8736ea39c78368ba8a8a4dac27e897656123d30889a47b15c36e5'


class Error(Exception):
    pass


# ------------------------------------------------------------------ bootloader

ERASE, WRITE, FINISH = 0x8A, 0x79, 0xA4
# Only our own bootloader has this: string 2, and the command that reads flash. Feature report 4 brings the data.
BOOT_NAME, READ, READ_REPORT = 'Hunter PC dongle boot 1', 0xB6, 4

# The bootloader replaces each byte b it gets by HIGH[b >> 3] * 8 + (b & 7), so the tool sends the reverse.
HIGH = (1, 0, 21, 20, 13, 12, 31, 30, 3, 2, 25, 24, 5, 4, 19, 18,
        29, 28, 7, 6, 15, 14, 27, 26, 9, 8, 23, 22, 11, 10, 17, 16)
SCRAMBLE = bytes(HIGH.index(byte >> 3) << 3 | byte & 7 for byte in range(256))


def packet(command, address, count, data=b''):
    """03 (report number), B5 38, command, address (high, low), count, sum, data. Then all but the first scrambled."""
    if not APP <= address < SIZE or address + max(len(data), count * PAGE if command == ERASE else 0) > SIZE:
        raise ValueError('address 0x%04X is not allowed' % address)      # the bootloader itself wouldn't stop this
    content = bytearray((3, 0xB5, 0x38, command, address >> 8, address & 0xFF, count, 0)) + bytes(data).ljust(56, b'\0')
    content[7] = sum(content) & 0xFF
    return content[:1] + content[1:].translate(SCRAMBLE)


class Bootloader:
    """send(64 bytes) -> True if the dongle accepted the packet."""

    def __init__(self, send):
        self.send = send

    def do(self, what, *fields):
        if not self.send(bytes(packet(*fields))):
            raise Error('The dongle did not accept a packet (%s).' % what)

    def write(self, image, correction=None):
        """Erases, writes, and starts the firmware, but only if the dongle accepted everything.
        correction: None leaves the page with the stick correction alone, if the image has nothing there. Otherwise that
        page is written too.
        Returns whether the last packet was confirmed: the dongle may restart before it answers."""
        for address in range(APP, SIZE, PAGE):
            if address != CORRECTION_PAGE or correction or not keeps_correction(image):
                self.do('erasing 0x%04X' % address, ERASE, address, 1)
            progress('Erasing', address + PAGE - APP, SIZE - APP)
        for address in range(APP, SIZE, CHUNK):
            data = image[address:min(address + CHUNK, END)]
            if data.strip(b'\xFF'):
                self.do('writing 0x%04X' % address, WRITE, address, len(data), data)
            progress('Writing', address + CHUNK - APP, SIZE - APP)
        self.do_correction(correction or NO_CORRECTION)
        return self.send(bytes(packet(FINISH, APP, 0)))

    def do_correction(self, scales):
        """Into the erased page. The mark comes last, so that half a correction is never used."""
        if scales != NO_CORRECTION:
            self.do('writing the correction', WRITE, CORRECTION_PAGE + len(CORRECTION_MARK), len(scales), bytes(scales))
            self.do('writing the correction', WRITE, CORRECTION_PAGE, len(CORRECTION_MARK), CORRECTION_MARK)

    def write_correction(self, scales):
        """The firmware stays as it is. The start-up checksum was cleared on the way into update mode, so its page has
        to be erased for a new one."""
        self.do('erasing the correction', ERASE, CORRECTION_PAGE, 1)
        self.do_correction(scales)
        self.do('erasing the checksum', ERASE, SUM_PAGE, 1)
        return self.send(bytes(packet(FINISH, APP, 0)))


def progress(label, done, total):
    if sys.stdout.isatty():
        print('\r%-8s %3d%%' % (label, 100 * done // total), end='\n' if done == total else '', flush=True)
    elif done == total:
        print('%-8s 100%%' % label)


# ---------------------------------------------------------------------- images

def is_ours(image):
    return image[MARK_AT:MARK_AT + len(MARK)] == MARK


def keeps_correction(image):
    return is_ours(image) and not image[CORRECTION_PAGE:CORRECTION_PAGE + PAGE].strip(b'\xFF')


def is_firmware(image):
    if len(image) != SIZE or image[APP] != 2:           # it starts with a jump
        return False
    start_page = image[APP:APP + 256]
    official = hashlib.sha256(start_page).hexdigest() == START_PAGE
    return (is_ours(image) or official) and sum(start_page) & 0xFFFF == struct.unpack_from('<H', image, END)[0]


def load(path):
    try:
        with open(path, 'rb') as file:
            image = file.read()
    except OSError as error:
        advice = '\nBuild it first, see docs/building.md.' if path == IMAGE else ''
        raise Error('Could not read %s: %s%s' % (path, error.strerror, advice))
    if image[:2] == b'MZ':
        image = image[IN_UPDATER:IN_UPDATER + SIZE]
    if not is_firmware(image):
        raise Error('%s is not firmware for the Hunter PC dongle (BM-973).' % path)
    return image


def describe(image):
    if hashlib.sha256(image).hexdigest() == OFFICIAL:
        return 'the official firmware of 2024-04-19'
    text = 'sha256 %s...' % hashlib.sha256(image).hexdigest()[:16]
    first_jumps = image[APP:APP + 3], image[0x41AE:0x41B1], image[0x3CF3:0x3CF6]        # the last two: older builds
    if b'\x02\x70\x00' in first_jumps:                 # to the safety net
        text += '\n          A TEST BUILD: after it has run once or twice, the dongle starts in update mode.'
    return text


# ------------------------------------------------------------ stick correction

def valid(scales):
    return len(scales) == 8 and NO_CORRECTION[0] <= min(scales) and max(scales) <= MOST


def load_correction(path):
    """The 8 values in a file as calibrate.py of the Xbox dongle's firmware writes it."""
    try:
        with open(path, encoding='utf-8') as file:
            lines = re.findall(r'^STICK_SCALE=([0-9]{1,3}(?:, *[0-9]{1,3})*)\s*$', file.read(), re.M)
    except (OSError, UnicodeError) as error:
        raise Error('Could not read %s: %s' % (path, getattr(error, 'strerror', None) or 'not a text file'))
    scales = [int(value) for value in lines[0].split(',')] if len(lines) == 1 else []
    if not valid(scales):
        raise Error('%s needs one line STICK_SCALE= with 8 numbers from 128 to 192.' % path)
    return scales


def describe_correction(scales):
    names = [stick + ' ' + way for stick in ('left stick', 'right stick') for way in ('left', 'right', 'up', 'down')]
    return ', '.join('%s +%.0f %%' % (name, (scale - 128) * 100 / 128)
                     for name, scale in zip(names, scales) if scale != 128) or 'none'


def get_correction(path, port):
    """The one that the firmware on the dongle uses. None: no answer, or firmware that can't have one there."""
    answer = get_string(path, port, CORRECTION_STRING, 0x0409) or b''
    return list(answer[2:]) if answer[:2] == b'\x0A\x03' and valid(answer[2:]) else None


def read_correction(link):
    """The one in the flash, NO_CORRECTION if there is none. None: the bootloader can't read, so it isn't ours."""
    boot = find([BOOT])
    name = len(boot) == 1 and get_string(*boot[0][:2], 2, 0x0409)
    if not name or name[2:] != BOOT_NAME.encode('utf-16-le') or not link.send(bytes(packet(READ, CORRECTION_PAGE, 0))):
        return None
    report = link.feature()
    if not report or report[:3] != bytes((READ_REPORT, CORRECTION_PAGE >> 8, CORRECTION_PAGE & 0xFF)):
        return None
    mark, scales = report[3:3 + len(CORRECTION_MARK)], list(report[3 + len(CORRECTION_MARK):][:8])
    return scales if mark == CORRECTION_MARK and valid(scales) else NO_CORRECTION


# ----------------------------------------------------------------- Windows USB

if os.name == 'nt':
    from ctypes.wintypes import BOOLEAN, DWORD, HWND, LPCWSTR, ULONG, USHORT, WORD

    VOID_P = ctypes.c_void_p

    class GUID(ctypes.Structure):
        _fields_ = [('a', DWORD), ('b', WORD), ('c', WORD), ('d', ctypes.c_ubyte * 8)]

    class InterfaceData(ctypes.Structure):
        _fields_ = [('cbSize', DWORD), ('guid', GUID), ('flags', DWORD), ('reserved', ctypes.c_size_t)]

    class Attributes(ctypes.Structure):
        _fields_ = [('size', ULONG), ('vid', USHORT), ('pid', USHORT), ('version', USHORT)]

    class Caps(ctypes.Structure):
        _fields_ = [('usage', USHORT), ('page', USHORT), ('input', USHORT), ('output', USHORT),
                    ('feature', USHORT), ('rest', USHORT * 27)]

    kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
    setupapi = ctypes.WinDLL('setupapi', use_last_error=True)
    hid = ctypes.WinDLL('hid', use_last_error=True)
    setupapi.SetupDiGetClassDevsW.restype = VOID_P
    setupapi.SetupDiGetClassDevsW.argtypes = [VOID_P, LPCWSTR, HWND, DWORD]
    setupapi.SetupDiEnumDeviceInterfaces.argtypes = [VOID_P, VOID_P, VOID_P, DWORD, VOID_P]
    setupapi.SetupDiGetDeviceInterfaceDetailW.argtypes = [VOID_P, VOID_P, VOID_P, DWORD, VOID_P, VOID_P]
    setupapi.SetupDiDestroyDeviceInfoList.argtypes = [VOID_P]
    hid.HidD_GetAttributes.argtypes = [VOID_P, VOID_P]
    hid.HidD_GetPreparsedData.argtypes = [VOID_P, VOID_P]
    hid.HidD_FreePreparsedData.argtypes = [VOID_P]
    hid.HidP_GetCaps.argtypes = [VOID_P, VOID_P]
    hid.HidD_SetOutputReport.argtypes = [VOID_P, VOID_P, ULONG]
    hid.HidD_GetFeature.argtypes = [VOID_P, VOID_P, ULONG]
    for function in (hid.HidD_GetAttributes, hid.HidD_GetPreparsedData, hid.HidD_SetOutputReport, hid.HidD_GetFeature):
        function.restype = BOOLEAN
    kernel32.CreateFileW.restype = VOID_P
    kernel32.CreateFileW.argtypes = [LPCWSTR, DWORD, DWORD, VOID_P, DWORD, DWORD, VOID_P]
    kernel32.CloseHandle.argtypes = [VOID_P]
    kernel32.DeviceIoControl.argtypes = [VOID_P, DWORD, VOID_P, DWORD, VOID_P, DWORD, VOID_P, VOID_P]

    HID_GUID = GUID(0x4D1E55B2, 0xF16F, 0x11CF, (ctypes.c_ubyte * 8)(0x88, 0xCB, 0, 0x11, 0x11, 0, 0, 0x30))
    HUB_GUID = GUID(0xF18A0E88, 0xC30C, 0x11D0, (ctypes.c_ubyte * 8)(0x88, 0x15, 0, 0xA0, 0xC9, 0x06, 0xBE, 0xD8))
    GENERIC_READ, GENERIC_WRITE = 0x80000000, 0x40000000
    HUB_INFO, PORT_INFO, PORT_DESCRIPTOR = 0x220408, 0x220448, 0x220410     # hub driver IOCTLs


def win_error(what):
    return OSError('%s (Windows error %d)' % (what, ctypes.get_last_error()))


def interfaces(guid):
    """The device paths of an interface class."""
    paths = []
    info = setupapi.SetupDiGetClassDevsW(ctypes.byref(guid), None, None, 0x12)   # present, interface class
    try:
        while True:
            interface = InterfaceData(ctypes.sizeof(InterfaceData))
            if not setupapi.SetupDiEnumDeviceInterfaces(info, None, ctypes.byref(guid), len(paths),
                                                        ctypes.byref(interface)):
                return [path for path in paths if path]
            need = DWORD()
            setupapi.SetupDiGetDeviceInterfaceDetailW(info, ctypes.byref(interface), None, 0, ctypes.byref(need), None)
            buffer = ctypes.create_string_buffer(max(need.value, 8))
            ctypes.cast(buffer, ctypes.POINTER(DWORD))[0] = 8 if ctypes.sizeof(VOID_P) == 8 else 6
            ok = setupapi.SetupDiGetDeviceInterfaceDetailW(info, ctypes.byref(interface), buffer, need, None, None)
            paths.append(ctypes.wstring_at(ctypes.addressof(buffer) + 4) if ok else None)
    finally:
        setupapi.SetupDiDestroyDeviceInfoList(info)


def open_path(path, access):
    handle = kernel32.CreateFileW(path, access, 3, None, 3, 0, None)      # shared, existing
    return None if handle == VOID_P(-1).value else handle


def ioctl(handle, code, buffer):
    """Returns the length of the answer, which is in buffer then, or -1."""
    length = DWORD()
    done = kernel32.DeviceIoControl(handle, code, buffer, len(buffer), buffer, len(buffer), ctypes.byref(length), None)
    return length.value if done else -1


def usb_ports():
    """[(hub path, port, vid, pid)] of every connected USB device."""
    devices = []
    for path in interfaces(HUB_GUID):
        hub = open_path(path, GENERIC_WRITE)
        if not hub:
            continue
        try:
            node = ctypes.create_string_buffer(256)
            if ioctl(hub, HUB_INFO, node) < 0:
                continue
            for port in range(1, node.raw[6] + 1):
                # USB_NODE_CONNECTION_INFORMATION_EX: port, device descriptor at 4, status at 31
                buffer = ctypes.create_string_buffer(struct.pack('<I', port), 35 + 30 * 11)
                if ioctl(hub, PORT_INFO, buffer) >= 35 and struct.unpack_from('<I', buffer.raw, 31)[0] == 1:
                    devices.append((path, port) + struct.unpack_from('<HH', buffer.raw, 12))
        finally:
            kernel32.CloseHandle(hub)
    return devices


def get_string(path, port, index, language, length=255):
    """Asks one device for a USB string through its hub. None if it does not answer."""
    hub = open_path(path, GENERIC_WRITE)
    if not hub:
        raise win_error('Could not open the USB hub')
    try:
        head = struct.pack('<IBBHHH', port, 0x80, 6, 0x0300 | index, language, length)
        buffer = ctypes.create_string_buffer(head, len(head) + length)
        size = ioctl(hub, PORT_DESCRIPTOR, buffer)
        return buffer.raw[len(head):size] if size > len(head) else None
    finally:
        kernel32.CloseHandle(hub)


def find(ids):
    return [device for device in usb_ports() if device[2:] in ids]


def wait_for(ids, seconds):
    end = time.monotonic() + seconds
    while True:
        found = find(ids)
        if found or time.monotonic() > end:
            return found
        time.sleep(0.3)


def is_dongle(path, port):
    text = VERSION.encode('utf-16-le')
    return get_string(path, port, 6, 0x0409) == bytes((2 + len(text), 3)) + text


def is_xbox_dongle(path, port, *ids):
    if ids == XBOX_BOOT:
        return True
    if ids not in XBOX_DONGLE_IDS or is_dongle(path, port):
        return False
    return (get_string(path, port, 1, 0x0409) or b'')[2:].decode('utf-16-le', 'replace') in XBOX_DONGLE_MAKERS


def refuse_xbox_dongle():
    if any(is_xbox_dongle(*device) for device in find(XBOX_DONGLE_IDS + [XBOX_BOOT])):
        raise Error('This looks like the Hunter dongle for the original Xbox. This firmware is only for the PC dongle (BM-973).\n'
                    'Nothing was written. Unplug it, plug in only the PC dongle, and try again.')


def dongles():
    return [device for device in find(MODES) if is_dongle(*device[:2])]


class HidLink:
    """The bootloader's HID interface."""

    def __init__(self, handle):
        self.handle = handle

    @classmethod
    def open(cls):
        for path in interfaces(HID_GUID):
            if 'vid_%04x&pid_%04x' % BOOT not in path.lower():
                continue
            handle = open_path(path, GENERIC_READ | GENERIC_WRITE)
            if not handle:
                continue
            attributes = Attributes(ctypes.sizeof(Attributes))
            known = hid.HidD_GetAttributes(handle, ctypes.byref(attributes))
            if known and (attributes.vid, attributes.pid) == BOOT and cls.output_size(handle) == 64:
                return cls(handle)
            kernel32.CloseHandle(handle)
        return None

    @staticmethod
    def output_size(handle):
        """The device also has a mouse interface, which takes no output."""
        preparsed, caps = VOID_P(), Caps()
        if not hid.HidD_GetPreparsedData(handle, ctypes.byref(preparsed)):
            return 0
        hid.HidP_GetCaps(preparsed, ctypes.byref(caps))
        hid.HidD_FreePreparsedData(preparsed)
        return caps.output

    def send(self, data):
        return bool(hid.HidD_SetOutputReport(self.handle, ctypes.create_string_buffer(data, 64), 64))

    def feature(self):
        """From our own bootloader, the next piece of flash: report number, address, 61 bytes. None if it failed."""
        report = ctypes.create_string_buffer(bytes((READ_REPORT,)), 64)
        return report.raw if hid.HidD_GetFeature(self.handle, report, 64) else None

    def close(self):
        kernel32.CloseHandle(self.handle)


def updater_running():
    """The official updater starts to write by itself when a dongle in update mode appears."""
    out = subprocess.run(['tasklist', '/FO', 'CSV', '/NH'], capture_output=True, text=True, errors='replace').stdout
    for row in csv.reader(io.StringIO(out)):
        name = row[0].lower() if row else ''
        if name.endswith('.exe') and ('dongle firmware' in name or 'hunter106' in name):
            return row[0]
    return None


def status():
    boot, found = find([BOOT]), dongles()
    for device in found:
        print('The dongle is connected and runs in %s mode (USB %04X:%04X).' % (MODES[device[2:]], *device[2:]))
        scales = get_correction(*device[:2])
        if scales:
            print('Stick correction, for original Xbox mode: %s.' % describe_correction(scales))
    if boot:
        print('A device is in update mode (USB %04X:%04X).' % BOOT)
    xbox = [device for device in find(XBOX_DONGLE_IDS + [XBOX_BOOT]) if is_xbox_dongle(*device)]
    if xbox:
        print('A device looks like the Hunter dongle for the original Xbox (USB %04X:%04X). '
              'This tool is not for it.' % xbox[0][2:])
    if not boot and not found and not xbox:
        print('No dongle found.')
        silent_dongle()


def silent_dongle():
    """Windows has no driver for original Xbox controllers and may stop passing on requests to them."""
    if any(get_string(*device[:2], 0, 0) is None for device in find(XBOX_IDS)):
        print('A device in original Xbox mode does not answer. If it is the PC dongle, unplug it and plug it in again.')


def enter_update_mode():
    """Returns whether the device was in update mode before, so that nobody could check what it is."""
    if find([BOOT]):
        return True
    found = dongles()
    if not found:
        print('Plug the dongle into this computer. Waiting up to 1 minute...')
        silent_dongle()
        end = time.monotonic() + 60
        while not found:
            if time.monotonic() > end:
                raise Error('No dongle found. Nothing was changed.')
            time.sleep(0.5)
            refuse_xbox_dongle()
            if find([BOOT]):
                return True
            found = dongles()
    if len(found) > 1:
        raise Error('More than one dongle found. Unplug the others and try again. Nothing was changed.')
    print('Dongle found (%s mode), switching it to update mode...' % MODES[found[0][2:]])
    get_string(found[0][0], found[0][1], 0xFF, 0x0409)
    if not wait_for([BOOT, OTHER_BOOT], 10):
        raise Error('The dongle did not go into update mode. Nothing was written. Replug it and try again.')
    if not find([BOOT]):
        raise Error('This dongle has another bootloader (USB %04X:%04X), which this tool does not know. Nothing was\n'
                    'written. It stays in update mode: use the official updater.' % OTHER_BOOT)
    return False


def connect():
    if len(find([BOOT])) > 1:
        raise Error('More than one device is in update mode. Unplug the others and try again.')
    for _ in range(25):
        time.sleep(0.2)         # Windows needs a moment to set the device up
        link = HidLink.open()
        if link:
            return link
    raise Error('The dongle is in update mode, but could not be opened. Close other programs that use it and try again.')


def ask(question, yes):
    return yes or input(question + ' [y/N] ').strip().lower() in ('y', 'yes')


def check_what_is_there():
    other = updater_running()
    if other:
        raise Error('Close the updater first (%s). It would write to the dongle at the same time.' % other)
    refuse_xbox_dongle()


def wait_for_firmware():
    """Returns the dongle when it runs again, None if it doesn't within 15 seconds."""
    end = time.monotonic() + 15
    while time.monotonic() < end:
        found = dongles()
        if found:
            return found[0]
        time.sleep(0.3)
    return None


def flash(image, yes):
    check_what_is_there()
    waiting = bool(find([BOOT]))
    if waiting:
        print('A device is in update mode. In this mode the tool cannot check that it is a Hunter PC dongle: other devices\n'
              'with a ShanWan chip look the same, also one variant of the Hunter dongle for the original Xbox.')
    for device in dongles():
        scales = get_correction(*device[:2])
        if scales and scales != NO_CORRECTION:
            print('Stick correction, %s: %s.' % ('stays on the dongle' if keeps_correction(image) else 'WILL BE ERASED',
                                                 describe_correction(scales)))
    print('Do not unplug the dongle while it writes.')
    if waiting:
        answer = input('If it is the PC dongle, type PC to write the firmware now: ')       # also with -y
        sure = answer.strip().lower() == 'pc'
    else:
        sure = ask('Write the firmware now?', yes)
    if not sure:
        print('Nothing was changed.')
        return
    if enter_update_mode() and not waiting:
        raise Error('A device in update mode appeared just now. Run the command again.')
    link = connect()
    try:
        # After an interrupted write, the page with the correction may be half erased, and our bootloader checks it at
        # each start. So write it anew.
        correction = read_correction(link) if waiting and keeps_correction(image) else None
        if correction and correction != NO_CORRECTION:
            print('Stick correction, stays on the dongle: %s.' % describe_correction(correction))
        Bootloader(link.send).write(image, correction)
    except (Error, OSError, KeyboardInterrupt) as error:
        raise Error('%s\n\nThe write did not finish. The bootloader was not touched, so this can be repeated:\n'
                    '  1. Unplug the dongle and plug it in again. It starts in update mode.\n'
                    '  2. Run the same command again, or use the official updater.' % (str(error) or 'Interrupted.'))
    finally:
        link.close()
    print('Written, the dongle checked every byte. Waiting for the firmware to start...')
    device = wait_for_firmware()
    if device:
        print('Done: the firmware is running (%s mode, USB %04X:%04X).' % (MODES[device[2:]], *device[2:]))
        return
    if find([BOOT]):
        raise Error('The dongle is still in update mode. Unplug it, plug it in again, and run the same command again.')
    raise Error('The firmware was written, but the dongle does not show up. Unplug it and plug it in again, then run:\n'
                '  python flash.py --status')


def calibrate(scales, yes):
    """Writes only the stick correction. Only to a dongle whose running firmware says that it can use one: the
    checksum is made anew for what is in the dongle, and that must not be half-written firmware."""
    check_what_is_there()
    if find([BOOT]):
        raise Error('A device is in update mode, so nobody can tell whether its firmware is complete. Write that first:\n'
                    '  python flash.py\nThen run this again. Nothing was changed.')
    found = dongles()
    if not found:
        silent_dongle()
        raise Error('No dongle found. Plug it in and run this again. Nothing was changed.')
    if len(found) > 1:
        raise Error('More than one dongle found. Unplug the others and try again. Nothing was changed.')
    now = get_correction(*found[0][:2])
    if not now:
        raise Error('The firmware on this dongle has no place for a stick correction, or it did not answer. Update it first:\n'
                    '  python flash.py\nThen run this again. Nothing was changed.')
    print('On the dongle now: %s.\nNew:               %s.' % (describe_correction(now), describe_correction(scales)))
    if now == scales:
        print('It is the same. Nothing was changed.')
        return
    print('Do not unplug the dongle while it writes.')
    if not ask('Write the stick correction now?', yes):
        print('Nothing was changed.')
        return
    if enter_update_mode():
        raise Error('A device in update mode appeared just now. Nothing was written. Replug the dongle and look: '
                    'python flash.py --status')
    link = connect()
    try:
        Bootloader(link.send).write_correction(scales)
    except (Error, OSError, KeyboardInterrupt) as error:
        raise Error('%s\n\nThe write did not finish. To repair it:\n'
                    '  1. Unplug the dongle and plug it in again. It starts in update mode.\n'
                    '  2. Write the firmware: python flash.py\n'
                    '  3. Run the same command again.' % (str(error) or 'Interrupted.'))
    finally:
        link.close()
    device = wait_for_firmware()
    if not device:
        raise Error('The dongle does not show up. Unplug it, plug it in again, and look: python flash.py --status\n'
                    'If it is in update mode, write the firmware first (python flash.py), then run the same command again.')
    after = get_correction(*device[:2])
    if after is None:
        print('Written, but the dongle did not say which correction it uses now. Look again: python flash.py --status')
    elif after != scales:
        raise Error('The dongle does not use the new correction, but: %s. Run the same command again.' % describe_correction(after))
    else:
        print('Done: the firmware uses it now, in original Xbox mode.')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('image', nargs='?', default=IMAGE, help='an image, an updater, or the word calibration')
    parser.add_argument('correction', nargs='?', metavar='FILE|none', help='only after calibration')
    parser.add_argument('--status', action='store_true', help='only look, change nothing')
    parser.add_argument('-y', dest='yes', action='store_true',
                        help='do not ask before writing, unless it is in update mode already')
    options = parser.parse_args()
    if options.correction and options.image != 'calibration':
        parser.error('only one image, please')
    try:
        if os.name != 'nt':
            raise Error('This tool only works on Windows.')
        if options.status:
            status()
        elif options.image == 'calibration':
            calibrate(NO_CORRECTION if options.correction == 'none' else load_correction(options.correction or CALIBRATION),
                      options.yes)
        else:
            image = load(options.image)       # before touching the dongle
            print('Firmware: %s\n          %s' % (options.image, describe(image)))
            flash(image, options.yes)
    except (Error, OSError) as error:
        print('\n%s' % error, file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print('\nStopped.', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
