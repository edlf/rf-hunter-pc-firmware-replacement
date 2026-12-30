# SPDX-License-Identifier: GPL-3.0-only
"""Builds our own bootloader for the Hunter PC dongle, in build/bootloader. Flashes nothing.

  python build_bootloader.py [--sdcc FOLDER]

  bootloader.bin   0x0000-0x09FF
  check.bin        the same USB code as a program in the place of the firmware. It writes nothing but its own checksum
                   (and two unused bytes of the bootloader, if the host asks for that). Runs once, then update mode
  installer.bin    replaces the bootloader, see bootloader_install.py
"""
import argparse
import hashlib
import json
import os
import re
import sys

import build

SOURCE = os.path.join(build.ROOT, 'bootloader')
OUT = os.path.join(build.ROOT, 'build', 'bootloader')

# The bootloader. Below BOOT: a jump, the interrupt vectors and the tables.
TABLES, BOOT, BOOT_SUM, APP = 0x0100, 0x0200, 0x09FE, 0x0A00
PAGE_SIZE = 512
HIGH_LEN = 32                           # k_high, the last table

# Programs in the place of the firmware. The installer keeps the old bootloader from PROGRAM_END on.
PROGRAM, PROGRAM_END = 0x0C00, 0x5000

RAM = range(0x20, 0x60)                 # for variables; 0x60-0x9F is the USB buffer
OFFICIAL_CHECK = 0x62D6                 # check() of the official bootloader
TEST = 0x0006, 0x08EC                   # unused bytes in the official bootloader


def check(data):
    """as in boot.c"""
    total = total_of_totals = 0
    for byte in data:
        total = total + byte & 0xFF
        total_of_totals = total_of_totals + total & 0xFF
    return total_of_totals << 8 | total


def read_symbols(folder, sources):
    """name: address, also of static functions and variables"""
    found = re.findall(r'^(?:[CD]:)? +([0-9A-F]{8}) +_(\w+)', build.read(folder, 'c.map'), re.M)
    for source in sources:
        listing = os.path.basename(source)[:-2] + '.rst'
        found += re.findall(r'^ +([0-9A-F]{6}) +\d+ +_(\w+)::?', build.read(folder, listing), re.M)
    return {name: int(address, 16) for address, name in found}


def used_ram(folder):
    """addresses of the variables, from the linker's table"""
    rows = re.findall(r'^0x(\w\w):\|(.*)\|$', build.read(folder, 'c.mem'), re.M)
    used = {int(start, 16) + i for start, row in rows for i, use in enumerate(row.split('|')) if use not in ' 0'}
    used = {address for address in used if address < RAM.stop}            # above it: the stack
    if len(rows) != 16 or not used <= set(RAM):
        sys.exit('data does not fit: %s' % sorted(map(hex, used)))
    return used


def compile_at(sdcc, name, address, end, sources, options=(), tables=None):
    """(the bytes up to end, symbols). They begin at address, or at tables if there are any below it."""
    folder = os.path.join(OUT, name)
    os.makedirs(folder, exist_ok=True)
    objects = []
    for source in sources:
        objects.append(os.path.join(folder, os.path.basename(source)[:-2] + '.rel'))
        build.run(sdcc, '--opt-code-size', '--Werror', *options, '-c', source, '-o', objects[-1])
    link = ['-Wl-bTABLES=0x%04X' % tables] if tables else []
    build.run(sdcc, '--code-loc', hex(address), '--data-loc', '0x30', '--xram-loc', '0x8200', '--xram-size', '0x100',
              *link, *objects, '-o', os.path.join(folder, 'c.ihx'))

    first = tables or address
    code = build.read_code(folder, first, end)
    symbols = read_symbols(folder, sources)
    ram = used_ram(folder)
    if symbols['entry'] != address:
        sys.exit('entry is not first')
    data = bytearray(b'\xff' * (end - first))
    for at, value in code.items():
        data[at - first] = value
    print('%-10s %d of %d bytes, %d of RAM' % (name, max(code) + 1 - address, end - address, len(ram)))
    return bytes(data), symbols


def bootloader(sdcc):
    code, symbols = compile_at(sdcc, 'bootloader', BOOT, BOOT_SUM, [os.path.join(SOURCE, 'boot.c')], tables=TABLES)
    if symbols['k_high'] + HIGH_LEN > BOOT:
        sys.exit('the tables do not fit')
    if symbols['first_page_end'] > BOOT + PAGE_SIZE:
        sys.exit('the start code does not fit in its page')
    image = bytearray(b'\xff' * APP)
    image[TABLES:BOOT_SUM] = code
    image[0:2] = 0x41, 0x00                             # ajmp 0200h. See install.c: the second byte is a nop
    for vector in range(3, TABLES, 8):                       # interrupts go to the firmware, as in the official one
        image[vector:vector + 3] = build.jump(build.USB_VECTOR if vector == 0x83 else APP + vector)
    image[BOOT_SUM:] = check(image[:BOOT_SUM]).to_bytes(2, 'little')
    return bytes(image), symbols


def program(sdcc, name, sources, *options):
    """a complete image that flash.py accepts"""
    code, symbols = compile_at(sdcc, name, PROGRAM, PROGRAM_END, sources, options)
    image = bytearray(b'\xff' * build.SIZE)
    image[PROGRAM:PROGRAM_END] = code
    image[APP:APP + 3] = build.jump(symbols['entry'])
    image[build.MARK_AT:build.MARK_AT + len(build.MARK)] = build.MARK
    build.checksum(image)
    return bytes(image), symbols


def write_c(path, data):
    """the new bootloader as an array, for the installer"""
    with open(path, 'w') as file:
        file.write('#include <stdint.h>\n'
                'extern const __code uint8_t k_new[];\n'
                'const __code uint8_t k_new[%d] = {%s};\n' % (len(data), ','.join(map(str, data))))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--sdcc', metavar='FOLDER', help='where SDCC is')
    sdcc = build.find_sdcc(parser.parse_args().sdcc)
    os.makedirs(OUT, exist_ok=True)

    built = {'bootloader': bootloader(sdcc)}
    built['check'] = program(sdcc, 'check', [os.path.join(SOURCE, 'boot.c')], '-DCHECK')
    new = os.path.join(OUT, 'new.c')
    write_c(new, built['bootloader'][0])
    defines = ['-DOFFICIAL_CHECK=%d' % OFFICIAL_CHECK, '-DTEST_1=%d' % TEST[0], '-DTEST_2=%d' % TEST[1]]
    built['installer'] = program(sdcc, 'installer', [os.path.join(SOURCE, 'install.c'), new], *defines)
    for name, (image, symbols) in built.items():
        with open(os.path.join(OUT, name + '.bin'), 'wb') as file:
            file.write(image)
        with open(os.path.join(OUT, name + '.json'), 'w') as file:
            json.dump(symbols, file)
        print('%s.bin sha256 %s' % (name, hashlib.sha256(image).hexdigest()))


if __name__ == '__main__':
    main()
