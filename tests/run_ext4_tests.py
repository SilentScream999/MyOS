#!/usr/bin/env python3
"""Run ext4 VFS, recovery and failure tests on disposable image copies."""
from pathlib import Path
import os
import re
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / '.storage-test'


def main():
    subprocess.run(['make', '-s', '.storage-test/ext4-test'], cwd=ROOT, check=True)
    # Build with the current formatter/journal code. A cached fixture can carry
    # transaction IDs and log records produced by an older implementation.
    original = OUT / 'ext4-fresh-fixture.img'
    subprocess.run(['python3', 'tools/make_usb_image.py', '--output', str(original),
                    '--fresh', '--root-mib', '192'], cwd=ROOT, check=True)
    disk = OUT / 'ext4-test-run.img'
    shutil.copyfile(original, disk)
    env = dict(os.environ, ASAN_OPTIONS='detect_leaks=0', UBSAN_OPTIONS='halt_on_error=1')
    subprocess.run(['clang++', '-std=c++20', '-O1', '-g', '-no-pie', '-fsanitize=address,undefined',
                    '-iquote', 'src/core', '-iquote', 'src/drivers', 'tests/ramfs_save_test.cpp', '-o', str(OUT / 'ramfs-save-test')], cwd=ROOT, check=True)
    subprocess.run([str(OUT / 'ramfs-save-test')], cwd=ROOT, env=env, check=True)
    for offsets in ([], ['-DCLOCK_UTC_OFFSET_MIN=-420'], ['-DRTC_UTC_OFFSET_MIN=420'],
                    ['-DCLOCK_UTC_OFFSET_MIN=330', '-DRTC_UTC_OFFSET_MIN=-330']):
        clock_binary=OUT/'file-time-test'
        subprocess.run(['clang++','-std=c++20','-O1','-g','-no-pie','-fsanitize=address,undefined',
                        *offsets,'tests/file_time_test.cpp','-o',str(clock_binary)],cwd=ROOT,check=True)
        subprocess.run([str(clock_binary)],cwd=ROOT,env=env,check=True)
    for mode in ('normal', 'crash', 'recover', 'write-fail', 'flush-fail', 'offline'):
        subprocess.run([str(OUT / 'ext4-test'), str(disk), mode], cwd=ROOT, env=env, check=True)
        if mode in ('normal', 'recover'):
            partition = OUT / 'ext4-test-partition.img'
            with disk.open('rb') as source:
                source.seek((2048 + 262144) * 512)
                partition.write_bytes(source.read())
            subprocess.run(['e2fsck', '-fn', str(partition)], check=True, capture_output=True)
            details=subprocess.check_output(['debugfs','-R','stat /time-b/future',str(partition)],stderr=subprocess.DEVNULL,text=True)
            # Independent Linux reader validates on-disk signed seconds + epoch
            # bits; the native getter alone could hide an encoding mistake.
            for field,expected in [('mtime',4323283200),('crtime',2147486400)]:
                match=re.search(r'\b'+field+r':\s+0x([0-9a-f]+):([0-9a-f]+)',details)
                assert match,details
                low,extra=(int(value,16) for value in match.groups())
                actual=(low if low<0x80000000 else low-0x100000000)+(extra&3)*0x100000000
                assert actual==expected,(field,actual,expected,details)
            print('PASS: Linux debugfs timestamps and extended epoch bits after '+mode,flush=True)
    # Model power loss at each write boundary in the package publication
    # transaction. Recovery must expose a complete old or complete new app.
    for budget in (*range(24), 1000):
        print(f'Exchange crash boundary {budget}', flush=True)
        shutil.copyfile(original, disk)
        subprocess.run([str(OUT / 'ext4-test'), str(disk), 'exchange-fault', str(budget)],
                       cwd=ROOT, env=env, check=True)
        subprocess.run([str(OUT / 'ext4-test'), str(disk), 'exchange-recover'],
                       cwd=ROOT, env=env, check=True)
        with disk.open('rb') as source:
            source.seek((2048 + 262144) * 512)
            partition.write_bytes(source.read())
        subprocess.run(['e2fsck', '-fn', str(partition)], check=True, capture_output=True)
    print('ext4 sanitizer, cold recovery, failure containment and Linux checker tests passed')


if __name__ == '__main__':
    main()
