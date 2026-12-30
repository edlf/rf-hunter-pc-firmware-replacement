# SPDX-License-Identifier: GPL-3.0-only
"""Replaces the bootloader of the Hunter PC dongle (BM-973) with our own, then writes the firmware.

  python bootloader_install.py                 with build/hunter106.bin
  python bootloader_install.py IMAGE.bin       with other firmware

Run build.py and build_bootloader.py first. The dongle has to run its normal firmware. The steps:
  1. The check program reads the old bootloader. It has to be the official one, otherwise nothing is replaced.
  2. The installer runs as firmware and writes the new one. This takes some seconds. DO NOT UNPLUG THE DONGLE:
     it survives that at almost every moment, but not while the first page is being erased.
  3. The new bootloader is read back and compared, and the firmware is written.
If this stops after step 2, run it again: it goes on.
"""
import argparse
import os
import sys

import bootloader_check
import flash

QUESTION = ('Replace the bootloader of this dongle? So far it worked on five of five real dongles. If it goes wrong,\n'
            'the dongle may never start again.')
OLD_IS_GONE = 'The old bootloader did not come back. Nothing was replaced. Replug the dongle and use flash.py.'
NEW_IS_MISSING = ('The new bootloader does not show up. If a device in update mode is there (python flash.py --status), '
                  'the old one is\nstill in the dongle: write the firmware with flash.py. Otherwise unplug the dongle, '
                  'plug it in again, wait 20 seconds, and look again.')


def new_is_running():
    return bootloader_check.running(bootloader_check.BOOT_NAME)


def old_is_running():
    return flash.find([flash.BOOT]) and not bootloader_check.running(bootloader_check.CHECK_NAME)


def read_bootloader():
    link = flash.connect()
    try:
        return bootloader_check.read(link, bootloader_check.APP)
    finally:
        link.close()


def replace(new, installer):
    """Afterwards the new bootloader is in update mode. False: the user said no."""
    if not bootloader_check.start_check_program(QUESTION):
        return False
    link = flash.connect()
    try:
        old, official = bootloader_check.examine(link)
        bootloader_check.leave(link)
    finally:
        link.close()
    if old != new:
        if not official:
            raise flash.Error('This is not the bootloader that we know. It was not replaced. '
                              'Write the firmware with flash.py.')
        print('It is the official bootloader. Replacing it. Do not unplug the dongle.')
        bootloader_check.wait(old_is_running, 15, OLD_IS_GONE)
        bootloader_check.write(installer)
    bootloader_check.wait(new_is_running, 60, NEW_IS_MISSING)
    return True


def run(path):
    firmware = flash.load(path)             # before touching the dongle
    installer = flash.load(os.path.join(bootloader_check.BUILD, 'installer.bin'))
    with open(os.path.join(bootloader_check.BUILD, 'bootloader.bin'), 'rb') as file:
        new = file.read()
    print('Firmware for afterwards: %s' % path)
    if not new_is_running() and not replace(new, installer):
        return
    if read_bootloader() != new:
        raise flash.Error('The bootloader in the dongle is not the expected one. '
                          'Leave the dongle plugged in and ask for help.')
    print('The new bootloader is in the dongle: read back, every byte is right. Now the firmware.')
    bootloader_check.write(firmware)
    bootloader_check.wait(flash.dongles, 15, 'The firmware was written, but the dongle does not show up. '
                          'Unplug it, plug it in again, and run: python flash.py --status')
    print('Done: new bootloader, and the firmware is running (%s mode).' % flash.MODES[flash.dongles()[0][2:]])


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('image', nargs='?', default=flash.IMAGE)
    options = parser.parse_args()
    try:
        run(options.image)
    except (flash.Error, OSError) as error:
        sys.exit('Error: %s' % error)


if __name__ == '__main__':
    main()
