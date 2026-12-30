# SPDX-License-Identifier: GPL-3.0-only
"""Reads the bootloader of a real Hunter PC dongle (BM-973), and finds out whether the chip lets a program write there.

  python bootloader_check.py                 read it, save it, compare it with the official one
  python bootloader_check.py --write-test    also clear two unused bytes in it (0x0006 and 0x08EC, FF -> 00)

Run build_bootloader.py first. The bootloader is saved in the folder backup.
This writes build/bootloader/check.bin in the place of the firmware, which runs once. Then the dongle is in the
update mode of its own bootloader, and flash.py puts the firmware back. The bootloader isn't replaced.
"""
import argparse
import hashlib
import os
import sys

import flash

ROOT = os.path.dirname(os.path.abspath(__file__))
BUILD = os.path.join(ROOT, 'build', 'bootloader')
OUT = os.path.join(ROOT, 'backup')

APP = 0x0A00                            # the bootloader is everything below this
OFFICIAL = '6c808f924dd5cda8d427e4e4eae6148c706634fd5f80b256bdac1e9b994591c1'       # sha256 of the official one
TEST = 0x0006, 0x08EC                   # unused bytes in it

# USB string 2. The official bootloader has none.
CHECK_NAME = 'Hunter PC dongle check'
BOOT_NAME = flash.BOOT_NAME

# Commands that the official bootloader doesn't have, see boot.c
READ, TEST_BIT = flash.READ, 0xB7


def packet(command, address):
    """as in flash.py, but for the bootloader's addresses too"""
    content = bytearray((3, 0xB5, 0x38, command, address >> 8, address & 0xFF, 0, 0)) + bytes(56)
    content[7] = sum(content) & 0xFF
    return bytes(content[:1] + content[1:].translate(flash.SCRAMBLE))


def read(link, end):
    """the flash from 0 to end"""
    if not link.send(packet(READ, 0)):
        raise flash.Error('The dongle does not take the read command.')
    data = b''
    while len(data) < end:
        report = link.feature()
        if not report or report[0] != flash.READ_REPORT or report[1] << 8 | report[2] != len(data):
            raise flash.Error('Reading stopped at 0x%04X.' % len(data))
        data += report[3:]
    return data[:end]


def running(name):
    """is the check program (CHECK_NAME) or our bootloader (BOOT_NAME) connected?"""
    text = bytes((2 + 2 * len(name), 3)) + name.encode('utf-16-le')
    return any(flash.get_string(*device[:2], 2, 0x0409) == text for device in flash.find([flash.BOOT]))


def write(image):
    link = flash.connect()
    try:
        flash.Bootloader(link.send).write(image)
    finally:
        link.close()


def wait(ready, seconds, message):
    end = flash.time.monotonic() + seconds
    while not ready():
        if flash.time.monotonic() > end:
            raise flash.Error(message)
        flash.time.sleep(0.3)


def start_check_program(question):
    """False: the user said no."""
    if flash.updater_running():
        raise flash.Error('Close the official updater first.')
    image = flash.load(os.path.join(BUILD, 'check.bin'))
    flash.refuse_xbox_dongle()
    started = running(CHECK_NAME)
    if not started and flash.find([flash.BOOT]):
        raise flash.Error('The dongle is in update mode. Write the normal firmware first (flash.py), '
                          'so that this tool can see what it is.')
    if not flash.ask(question, False):
        print('Nothing was changed.')
        return False
    if not started:
        if flash.enter_update_mode():
            raise flash.Error('A device in update mode appeared just now. Nothing was written.')
        write(image)
        wait(lambda: running(CHECK_NAME), 15,
             'The check program did not start. Unplug the dongle, plug it in again: it is in update mode. '
             'Then write the firmware with flash.py.')
    return True


def examine(link):
    """(the bootloader, whether it is the official one). Saves it."""
    data = read(link, APP)
    if read(link, APP) != data:
        raise flash.Error('Reading twice gave different results.')
    path = os.path.join(OUT, 'BM-973_bootloader_%s.bin' % hashlib.sha256(data).hexdigest()[:8])
    os.makedirs(OUT, exist_ok=True)
    with open(path, 'wb') as file:
        file.write(data)
    print('Saved: ' + os.path.normpath(path))
    untested = bytearray(data)
    for address in TEST:
        if data[address] == 0:                # cleared by an earlier write test
            untested[address] = 0xFF
    return data, hashlib.sha256(untested).hexdigest() == OFFICIAL


def test_writing(link, before):
    for address in TEST:
        if before[address] == 0xFF:
            link.send(packet(TEST_BIT, address))
    after = read(link, APP)
    results = ['0x%04X %s' % (address, 'can be written' if after[address] == 0 else 'is protected') for address in TEST]
    print('Write test: ' + ', '.join(results))
    other = [address for address in range(APP) if after[address] != before[address] and address not in TEST]
    if other:
        print('OTHER BYTES CHANGED: ' + ', '.join('0x%04X' % address for address in other))


def leave(link):
    """restarts into the update mode of the bootloader"""
    link.send(bytes(flash.packet(flash.FINISH, APP, 0)))


def run(write_test):
    print('This replaces the firmware for a moment. Afterwards write it again with flash.py.')
    if not start_check_program('Go on?'):
        return
    link = flash.connect()
    try:
        data, official = examine(link)
        if official:
            print('It is the official bootloader that we know.')
        elif len(set(data)) == 1:
            print('Every byte is %02X: the chip does not let a program read it.' % data[0])
        else:
            print('It DIFFERS from the one we know.')
        if write_test and official:
            test_writing(link, data)
        elif write_test:
            print('So no write test.')
        leave(link)
    finally:
        link.close()
    print('Done. The dongle is in update mode now. Put the firmware back:\n  python flash.py')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--write-test', action='store_true', help='clear the two unused bytes')
    options = parser.parse_args()
    try:
        run(options.write_test)
    except (flash.Error, OSError) as error:
        sys.exit('Error: %s' % error)


if __name__ == '__main__':
    main()
