#!/usr/bin/env python3
"""Exercise QEMU S3 on the boot path or from the running desktop."""
import argparse
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile
import time

import qemu_storage_smoke as smoke


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runtime', action='store_true', help='Suspend from the Start power menu')
    parser.add_argument('--usb', action='store_true', help='Suspend with a disposable copy of the USB root mounted')
    args = parser.parse_args()
    runtime = args.runtime or args.usb
    kernel = smoke.OUT / 'wyzar-s3-probe'
    assert kernel.is_file(), 'Run make .storage-test/wyzar-s3-probe first'
    symbols = subprocess.check_output(['nm', '-n', str(kernel)], text=True)

    def address(name):
        return re.search(rf'^([0-9a-f]+) [bBdD] \S*{name}$', symbols, re.M)[1]

    menu = address('g_menu_open')
    power = address('g_menu_power_open')
    shell_ready = address('g_terminal_shell_ready')
    shell_pid = address('g_terminal_shell_pid')
    with tempfile.TemporaryDirectory(prefix='acpi-s3-', dir=smoke.OUT) as directory:
        work = Path(directory)
        media = work / 'media'
        (media / 'boot').mkdir(parents=True)
        shutil.copyfile(kernel, media / 'boot/wyzar')
        for module in ('initrd.tar', 'init.elf'):
            source = smoke.ROOT / ('build/' + module if module.endswith('.elf') else module)
            assert source.is_file(), 'Run make initrd.tar init.elf first'
            shutil.copyfile(source, media / 'boot' / module)
        shutil.copyfile(smoke.ROOT / 'limine/limine-uefi-cd.bin', media / 'limine-uefi-cd.bin')
        config = (smoke.ROOT / 'limine.conf').read_text()
        if runtime:
            config += '\n\tcmdline: s3-runtime-test\n'
        (media / 'limine.conf').write_text(config)
        smoke.BOOT_ISO = True
        smoke.ISO_PATH = work / 'probe.iso'
        subprocess.run(['xorriso', '-as', 'mkisofs', '--efi-boot', 'limine-uefi-cd.bin',
                        '--efi-boot-part', '--efi-boot-image', '--protective-msdos-label',
                        str(media), '-o', str(smoke.ISO_PATH)], check=True, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)
        if args.usb:
            smoke.IMAGE = work / 'system.img'
            shutil.copyfile(smoke.ROOT / 'wyzar-usb.img', smoke.IMAGE)
        label = 'acpi-s3-usb' if args.usb else 'acpi-s3-runtime' if runtime else 'acpi-s3-probe'
        trace = smoke.OUT / f'{label}.log'
        q = smoke.Qemu(storage=args.usb, input_devices=args.usb, resolution=(1024, 768), extra_args=(
            '-accel', 'tcg', '-smp', '1', '-global', 'ICH9-LPC.disable_s3=0',
            '-debugcon', f'file:{trace}', '-device', 'isa-debug-exit,iobase=0xf4,iosize=0x04'))

        def read_scalar(symbol, size=1):
            state = work / 'flag.bin'
            assert not q.monitor(f'memsave 0x{symbol} {size} "{state}"')
            return int.from_bytes(state.read_bytes(), 'little')

        def wait_for_flag(symbol, timeout, message):
            deadline = time.monotonic() + timeout
            while read_scalar(symbol) != 1:
                assert time.monotonic() < deadline, message
                time.sleep(.15)

        def wait_for_trace(marker):
            deadline = time.monotonic() + 45
            while True:
                log = trace.read_text(errors='replace')
                if marker in log:
                    return log
                assert q.proc.poll() is None and time.monotonic() < deadline, log
                time.sleep(.15)

        def key(name):
            assert not q.monitor(f'sendkey {name} 75')
            time.sleep(.35)

        try:
            if runtime:
                wait_for_trace('s3: runtime ready')
                wait_for_flag(shell_ready, 20, 'Shell did not start before sleep')
                original_pid = read_scalar(shell_pid, 4)
                assert original_pid
                if args.usb:
                    q.type('write /home/s3-test.txt before\n', pause=.5)
                else:
                    window_count = address('g_window_count')
                    focused = address('g_focused_win_id')
                    initial_windows = read_scalar(window_count, 4)
                    key('meta_l')
                    q.type('notepad\n', pause=.5)
                    deadline = time.monotonic() + 10
                    while read_scalar(window_count, 4) <= initial_windows:
                        assert time.monotonic() < deadline, 'Notepad did not open before sleep'
                        time.sleep(.15)
                    time.sleep(.5)
                    original_window = read_scalar(focused, 4)
                    assert original_window != 0xffffffff
                for name in ('meta_l', 'tab', 'tab', 'ret'):
                    key(name)
                wait_for_flag(power, 5, 'Start power menu did not open')
                key('ret')
            deadline = time.monotonic() + 35
            while time.monotonic() < deadline and q.proc.poll() is None:
                if q.command('query-status')['status'] == 'suspended':
                    break
                time.sleep(.15)
            else:
                raise AssertionError('Guest did not enter S3: '+trace.read_text(errors='replace'))
            assert 's3: requesting suspend' in trace.read_text(errors='replace')
            q.command('system_wakeup')
            marker = 's3: live desktop resumed' if runtime else 's3: desktop presented after wake'
            log = wait_for_trace(marker)
            assert 's3: returned to original 64-bit kernel stack and CR3' in log
            assert 's3: PIT interrupts resumed' in log
            wait_for_flag(shell_ready, 20, 'The user-space shell did not reach its first read after wake')
            if runtime:
                assert read_scalar(shell_pid, 4) == original_pid
                if not args.usb:
                    assert read_scalar(focused, 4) == original_window
            ticks = address('g_tick_count')
            before_key = read_scalar(ticks, 8)
            irq_before_key = q.monitor('info irq')
            key('meta_l')
            try:
                wait_for_flag(menu, 5, 'Start did not open after wake')
            except AssertionError:
                q.command('screendump', {'filename': str(smoke.OUT / f'{label}-failure.ppm')})
                print(f'Before key: tick={before_key}\n{irq_before_key}')
                print(f'After key: tick={read_scalar(ticks, 8)}\n{q.monitor("info irq")}')
                raise
            if runtime:
                screenshot = smoke.OUT / f'{label}-resumed.ppm'
                q.command('screendump', {'filename': str(screenshot)})
                magic, size, depth, pixels = screenshot.read_bytes().split(b'\n', 3)
                assert (magic, size, depth) == (b'P6', b'1024 768', b'255'), (magic, size, depth)
                assert len(set(pixels)) > 32, 'The resumed desktop was blank'
                if args.usb:
                    assert 's3: verified and restored the USB system disk' in log, log
                    mouse = next(m for m in q.command('query-mice') if 'USB' in m['name'] or 'HID' in m['name'])
                    assert not q.monitor(f"mouse_set {mouse['index']}")
                    mouse_x = address('g_mouse_x')
                    x = read_scalar(mouse_x, 4)
                    assert not q.monitor('mouse_move -50 0')
                    deadline = time.monotonic() + 5
                    while read_scalar(mouse_x, 4) == x:
                        assert time.monotonic() < deadline, 'USB mouse did not move after wake'
                        time.sleep(.15)
                    key('esc')
                    q.type('append /home/s3-test.txt -after\n', pause=.5)
                    q.type('shutdown\n', pause=.1)
                    assert q.proc.wait(timeout=15) == 0, 'Guest shutdown failed after wake'
                else:
                    print('QEMU resumed the running desktop, Notepad, and shell, and Start responded to the keyboard',
                          flush=True)
            else:
                print('QEMU entered S3 during boot, resumed PIT interrupts, started the shell, and opened Start',
                      flush=True)
        finally:
            if q.proc.poll() is None:
                q.close()
            else:
                q.stream.close()
                q.sock.close()

        if args.usb:
            partition = work / 'root.img'
            with smoke.IMAGE.open('rb') as image, partition.open('wb') as volume:
                image.seek(446 + 16 + 8)  # MBR partition 2 start and length.
                start, sectors = struct.unpack('<II', image.read(8))
                image.seek(start * 512)
                for offset in range(0, sectors * 512, 1024 * 1024):
                    volume.write(image.read(min(1024 * 1024, sectors * 512 - offset)))
            subprocess.run(['e2fsck', '-fn', str(partition)], check=True, capture_output=True)
            data = subprocess.check_output(['debugfs', '-R', 'cat /home/s3-test.txt', str(partition)],
                                           stderr=subprocess.DEVNULL)
            assert data == b'before-after', data
            print('QEMU resumed the same desktop and ext4 mount, accepted post-wake USB input and writes, '
                  'and shut down with a clean filesystem', flush=True)


if __name__ == '__main__':
    main()
