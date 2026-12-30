# SPDX-License-Identifier: GPL-3.0-only
"""Builds the firmware for the Hunter PC dongle (BM-973). Writes files into the build folder only; flashes nothing.

  python build.py                        the firmware
  python build.py --safety-net           test build: runs twice, then update mode
  python build.py --updater UPDATER.exe  also makes a copy of the official updater that flashes this firmware

Needs SDCC 4.6.0 (see docs/building.md). The first 0xA00 bytes of the image are empty: that is the dongle's
bootloader, which is never written.
"""
import argparse
import glob
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.abspath(__file__))
VERSION = '4.6.0'
SOURCES = ['input.c', 'report.c', 'radio.c', 'switch.c', 'host.c', 'mode.c', 'usb.c', 'main.c', 'start.c']

# the official updater, and where the official image is in it
STOCK_SHA = '457e8e5503b8736ea39c78368ba8a8a4dac27e897656123d30889a47b15c36e5'
STOCK_START = 0xE6DB8

# flash
SIZE = 0x8000
PAGE = 0x0A00                           # the start page: the bootloader checks its sum and jumps to it
PAGE_SIZE = 0x100
USB_VECTOR = 0x0A8B                     # interrupts arrive at PAGE + 3, + 11, + 19...; this is the USB one
MARK_AT, MARK = 0x0B00, b'Hunter PC dongle BM-973'      # flash.py looks for this
CODE, CODE_END = 0x4200, 0x7000         # C code
NET_AT = 0x7000                         # the safety net of test builds; nothing of ours is behind it, but these pages are used:
                                        # 0x7A00 stick correction (report.c), 0x7C00 saved mode (mode.c), 0x7E00 checksum
SUM_AT = 0x7FFE                         # checksum of the start page
EMPTY = 0xFF

# RAM
FLAGS = 0x20                            # internal: flags
DATA, DATA_END = 0x30, 0x60             # internal: variables; 0x60-0x9F is a USB buffer, then comes the stack
XRAM, XRAM_END = 0x8200, 0x8700         # external; USB buffers are below

LJMP, RETI = 0x02, 0x32                 # 8051 instructions


# ------------------------------------------------------------------- compiler

def find_sdcc(given):
    """sdcc: --sdcc, a toolchain folder here or next to this one, the usual place, then PATH"""
    exe = 'sdcc.exe' if os.name == 'nt' else 'sdcc'
    if given:
        folders = [given]
    else:
        folders = sorted(glob.glob(os.path.join(ROOT, 'toolchain', '*')))
        folders.append(os.path.join(ROOT, 'toolchain'))
        folders += sorted(glob.glob(os.path.join(ROOT, '..', 'toolchain', '*')))
        folders.append(os.path.join(os.environ.get('ProgramFiles', ''), 'SDCC'))
    found = [path for path in (os.path.join(folder, 'bin', exe) for folder in folders) if os.path.isfile(path)]
    if not found and not given and shutil.which('sdcc'):
        found = [shutil.which('sdcc')]
    if not found:
        sys.exit('SDCC not found. Install it, or use --sdcc FOLDER (see docs/building.md).')
    version = subprocess.run([found[0], '--version'], capture_output=True, text=True).stdout
    if ' %s ' % VERSION not in version:
        sys.exit('this build needs SDCC %s; other versions are untested. Found:\n%s' % (VERSION, version.strip()))
    return found[0]


def run(sdcc, *args):
    result = subprocess.run([sdcc, '-mmcs51', '--model-small', '--std-c11', *args], capture_output=True, text=True)
    if result.stdout.strip() or result.stderr.strip():
        print((result.stdout + result.stderr).strip())
    if result.returncode:
        sys.exit('compiler error')


def compile_and_link(sdcc, folder):
    """Makes c.ihx (the code), c.map, c.mem and a listing for each source file."""
    objects = []
    for source in SOURCES:
        object_file = os.path.join(folder, source[:-2] + '.rel')
        run(sdcc, '--opt-code-size', '--Werror', '-c', os.path.join(ROOT, 'src', source), '-o', object_file)
        objects.append(object_file)
    run(sdcc, '--code-loc', hex(CODE), '--data-loc', hex(DATA),
        '--xram-loc', hex(XRAM), '--xram-size', hex(XRAM_END - XRAM), *objects, '-o', os.path.join(folder, 'c.ihx'))


# ----------------------------------------------- reading the compiler's output

def read(folder, name):
    with open(os.path.join(folder, name)) as file:
        return file.read()


def read_code(folder, start=CODE, end=CODE_END):
    """c.ihx -> {address: byte}. Stops if there is code outside start to end."""
    code = {}
    for line in read(folder, 'c.ihx').splitlines():
        record = bytes.fromhex(line[1:])
        length, address, kind = record[0], record[1] << 8 | record[2], record[3]
        if sum(record) & 0xFF:
            sys.exit('bad line in c.ihx')
        if kind == 1:                   # the end
            continue
        if kind != 0:
            sys.exit('unexpected record in c.ihx')
        for at, byte in enumerate(record[4:4 + length], address):
            if not start <= at < end or at in code:
                sys.exit('C code does not fit at %04x' % at)
            code[at] = byte
    return code


def read_symbols(folder):
    """Where the functions and variables are: {name: (C code, D internal RAM, B flag or X external RAM, address)}"""
    kinds = {'CSEG': 'C', 'CONST': 'C', 'DSEG': 'D', 'BSEG': 'B', 'XSEG': 'X'}
    symbols, kind = {}, None
    for line in read(folder, 'c.map').splitlines():
        area = re.match(r'(\w+) +[0-9A-F]{8} +[0-9A-F]{8} =', line)
        if area:
            kind = kinds.get(area[1])
        symbol = re.match(r'(?:[CD]:)? +([0-9A-F]{8}) +_(\w+)', line)
        if symbol and kind:
            symbols[symbol[2]] = kind, int(symbol[1], 16)
    # the map leaves the flags out
    for address, name in re.findall(r'^ +([0-9A-F]{6}) +\d+ +_(b_\w+)::', read(folder, 'main.rst'), re.M):
        symbols[name] = 'B', int(address, 16)
    return symbols


def check_memory(folder):
    """Stops if the variables are not where start.c clears them, or share memory with something else.
    Returns the bytes used: (internal, external)"""
    # c.mem has a chart of the internal RAM: 16 lines, one letter for each byte in use
    rows = re.findall(r'^0x(\w\w):\|(.*)\|$', read(folder, 'c.mem'), re.M)
    chart = {int(start, 16) + i: use for start, row in rows for i, use in enumerate(row.split('|')) if use != ' '}
    registers = {address for address, use in chart.items() if address < 8 and use == '0'}
    internal = set(chart) - registers
    if len(rows) != 16 or not internal <= set(range(FLAGS, DATA_END)):
        sys.exit('C data does not fit: %s' % sorted(map(hex, internal)))

    areas = {name: (int(start, 16), int(size, 16)) for name, start, size in
             re.findall(r'^(\w+)\s+([0-9A-F]{8})\s+([0-9A-F]{8}) =', read(folder, 'c.map'), re.M)}
    start, external = areas.get('XSEG', (XRAM, 0))
    if external and (start < XRAM or start + external > XRAM_END):
        sys.exit('C variables do not fit in external RAM')
    for name in ('ISEG', 'XISEG', 'PSEG', 'BIT_BANK'):
        if areas.get(name, (0, 0))[1]:
            sys.exit('C code uses %s, which is not cleared or saved' % name)

    # the USB interrupt must not share memory with the main program
    parts = re.split(r'\.area\s+', read(folder, 'usb.rst'))
    if any(part.startswith('OSEG') and '.ds' in part for part in parts):
        sys.exit('usb.c uses overlay memory: is "#pragma nooverlay" missing?')
    return len(internal), external


# ------------------------------------------------------------------- the image

def put(image, address, data):
    if set(image[address:address + len(data)]) != {EMPTY}:
        sys.exit('no space at %04x' % address)
    image[address:address + len(data)] = data


def jump(address):
    return bytes((LJMP, address >> 8, address & 0xFF))


def checksum(image):
    image[SUM_AT:] = (sum(image[PAGE:PAGE + PAGE_SIZE]) & 0xFFFF).to_bytes(2, 'little')


def build(sdcc, name):
    """Returns (image, symbols). name: the folder in build/files for the compiler's files, so that several
    builds can run at the same time."""
    folder = os.path.join(ROOT, 'build', 'files', name)
    os.makedirs(folder, exist_ok=True)
    compile_and_link(sdcc, folder)
    code, symbols = read_code(folder), read_symbols(folder)
    internal, external = check_memory(folder)

    image = bytearray([EMPTY]) * SIZE
    for address, byte in code.items():
        image[address] = byte
    put(image, PAGE, jump(symbols['start'][1]))
    for vector in range(PAGE + 3, PAGE + PAGE_SIZE, 8):
        put(image, vector, jump(symbols['usb_interrupt'][1]) if vector == USB_VECTOR else bytes([RETI]))
    put(image, MARK_AT, MARK)
    checksum(image)
    print('C code %d bytes, %d bytes of internal and %d of external RAM' % (len(code), internal, external))
    return bytes(image), symbols


NET = bytes.fromhex(
    'd2d1'          # setb PSW.1            flash registers
    '907ffd'        # mov  dptr,#7FFDh      first start: clear only this byte, as a note
    '7f01'          # mov  r7,#1
    'e4'            # clr  a
    '93'            # movc a,@a+dptr
    '7002'          # jnz  L
    'a3'            # inc  dptr             second start: clear the checksum, 7FFEh and 7FFFh
    '0f'            # inc  r7
    '8583df'        # L: mov 0DFh,dph
    '8582de'        # mov  0DEh,dpl
    '75dd00'        # mov  0DDh,#0
    '75dc5d'        # mov  0DCh,#5Dh
    '75dc74'        # mov  0DCh,#74h
    '7e00'          # mov  r6,#0            the wait is limited, so it can't hang here
    '7d00'          # mov  r5,#0
    'e5dc'          # W: mov a,0DCh
    '20e704'        # jb   acc.7,D
    'ddf9'          # djnz r5,W
    'def7'          # djnz r6,W
    '53dc7f'        # D: anl 0DCh,#7Fh
    'a3'            # inc  dptr
    'dfde'          # djnz r7,L
    'c2d1')         # clr  PSW.1            then what the first jump led to


def add_safety_net(original):
    """The build runs twice: after flashing, and once more after replugging. The first thing it does in the second
    run is clear its own checksum, as the original does to enter update mode. So the third time the bootloader
    stays in update mode, whatever the rest of the firmware does."""
    image = bytearray(original)
    if image[PAGE] != LJMP:
        sys.exit('no firmware for the PC dongle')
    first_jump = bytes(image[PAGE:PAGE + 3])
    put(image, NET_AT, NET + first_jump)
    image[PAGE:PAGE + 3] = jump(NET_AT)
    checksum(image)
    return bytes(image)


# ----------------------------------------------------------------- the updater

def read_updater(path):
    with open(path, 'rb') as file:
        exe = file.read()
    if hashlib.sha256(exe[STOCK_START:STOCK_START + SIZE]).hexdigest() != STOCK_SHA:
        sys.exit('This is not the official updater "USB Dongle Firmware - BM-973(MY-X19)-2024-0419".')
    return exe


def patch_updater(exe, image):
    """Everything but the bootloader, which stays the official one."""
    return exe[:STOCK_START + PAGE] + image[PAGE:] + exe[STOCK_START + SIZE:]


def save(name, data):
    with open(os.path.join(ROOT, 'build', name), 'wb') as file:
        file.write(data)
    print(os.path.join('build', name), 'sha256', hashlib.sha256(data).hexdigest())


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--safety-net', action='store_true')
    parser.add_argument('--updater', metavar='UPDATER.exe')
    parser.add_argument('--sdcc', metavar='FOLDER', help='where SDCC is')
    options = parser.parse_args()

    exe = read_updater(options.updater) if options.updater else None
    sdcc = find_sdcc(options.sdcc)
    name = 'hunter106' + ('_test' if options.safety_net else '')
    image, symbols = build(sdcc, name)
    if options.safety_net:
        image = add_safety_net(image)
    save(name + '.bin', image)
    if exe:
        save(name + '_updater.exe', patch_updater(exe, image))
    with open(os.path.join(ROOT, 'build', name + '.sym'), 'w') as file:
        json.dump(symbols, file, indent=0)                 # for the tests


if __name__ == '__main__':
    main()
