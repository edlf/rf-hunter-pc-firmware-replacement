# SPDX-License-Identifier: GPL-3.0-only
"""Makes the release zip: the project's files, with the firmware and the bootloader already built.

  python release.py              -> release/hunter-pc-dongle-firmware.zip

Everything is built from a copy of the files that go into the zip, so the two always belong together. Only files that
git knows are in it. If anything fails, an existing zip stays as it is.

Needs git, and SDCC (see docs/building.md).
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import time
import zipfile

import build

NAME = 'hunter-pc-dongle-firmware'      # of the zip and of the folder in it
ZIP = os.path.join(build.ROOT, 'release', NAME + '.zip')
FIRMWARE, BOOTLOADER = 'build/hunter106.bin', 'build/bootloader/bootloader.bin'
BUILT = [FIRMWARE, BOOTLOADER, 'build/bootloader/check.bin', 'build/bootloader/installer.bin']
HASH_IN = {FIRMWARE: 'docs/building.md', BOOTLOADER: 'docs/bootloader.md'}      # these have the sha256


def git(*arguments):
    try:
        result = subprocess.run(['git', '-c', 'core.quotePath=false', *arguments], cwd=build.ROOT,
                                capture_output=True, text=True, encoding='utf-8')
    except FileNotFoundError:
        sys.exit('git not found')
    if result.returncode:
        sys.exit('git %s failed. This works only in the git repository, not in an unpacked release.\n%s'
                 % (arguments[0], result.stderr))
    return result.stdout


def project_files():
    top = git('rev-parse', '--show-toplevel').strip()
    if not os.path.samefile(top, build.ROOT):
        sys.exit('This folder is not a git repository of its own, but part of %s.' % top)
    changes = git('status', '--porcelain')
    if changes:
        print('note: not everything is committed. Changed files go into the zip as they are now, '
              'new ones (??) are left out:\n' + changes.rstrip('\n'))
    return git('ls-files', '-z').rstrip('\0').split('\0')


def copy(files, folder):
    for name in files:
        source, target = os.path.join(build.ROOT, name), os.path.join(folder, name)
        if not os.path.isfile(source):
            sys.exit('%s is in git, but not here. No zip was made.' % name)
        os.makedirs(os.path.dirname(target), exist_ok=True)
        shutil.copyfile(source, target)


def build_in(folder, sdcc):
    for script in 'build.py', 'build_bootloader.py':
        result = subprocess.run([sys.executable, script, '--sdcc', sdcc], cwd=folder, capture_output=True, text=True)
        if result.returncode:
            sys.exit('%s%s\nThe build failed. No zip was made.' % (result.stdout, result.stderr))
        print(result.stdout, end='')


def check_hashes(folder):
    for name, document in HASH_IN.items():
        with open(os.path.join(folder, name), 'rb') as file:
            digest = hashlib.sha256(file.read()).hexdigest()
        with open(os.path.join(folder, document), encoding='utf-8') as file:
            if digest not in file.read():
                sys.exit('The sha256 in %s is not that of this %s. No zip was made.\nIt has to be %s'
                         % (document, name, digest))


def pack(folder, files, target):
    # the date of the last commit, so that the same files give the same zip
    date = time.gmtime(int(git('log', '-1', '--format=%ct')))[:6]
    with zipfile.ZipFile(target, 'w') as archive:
        for name in files:
            info = zipfile.ZipInfo(NAME + '/' + name, date)
            info.external_attr = 0o644 << 16
            with open(os.path.join(folder, name), 'rb') as file:
                archive.writestr(info, file.read(), zipfile.ZIP_DEFLATED)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--sdcc', metavar='FOLDER', help='where SDCC is')
    compiler = build.find_sdcc(parser.parse_args().sdcc)
    sdcc = os.path.dirname(os.path.dirname(os.path.abspath(compiler)))      # FOLDER/bin/sdcc.exe
    files = project_files()
    with tempfile.TemporaryDirectory() as temporary:
        folder = os.path.join(temporary, NAME)
        copy(files, folder)
        build_in(folder, sdcc)
        check_hashes(folder)
        made = os.path.join(temporary, 'release.zip')
        pack(folder, files + BUILT, made)
        os.makedirs(os.path.dirname(ZIP), exist_ok=True)
        shutil.copyfile(made, ZIP)
    with open(ZIP, 'rb') as file:
        data = file.read()
    print('made %s: %d files, %d bytes, sha256 %s'
          % (ZIP, len(files + BUILT), len(data), hashlib.sha256(data).hexdigest()))


if __name__ == '__main__':
    main()
