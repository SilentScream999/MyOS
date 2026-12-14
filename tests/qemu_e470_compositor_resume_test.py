"""Verify compositor placement across two S3 cycles on a packaged E470 image."""
import argparse
import os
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
    parser.add_argument('image', type=Path)
    parser.add_argument('--audio', action='store_true', help='Keep an MP3 playing through both wakes')
    parser.add_argument('--usb-audio', action='store_true', help='Play the MP3 from a hotplugged FAT32 disk')
    parser.add_argument('--exfat', action='store_true', help='Exercise the external audio drive with exFAT')
    parser.add_argument('--firmware-status', action='store_true', help='Check actual _SST AML arguments and ordering')
    parser.add_argument('--power-button', action='store_true', help='Request the first sleep through the ACPI power-button event')
    parser.add_argument('--normal-boot', action='store_true', help='Use automatic S3 selection from the ordinary boot entry')
    parser.add_argument('--cycles', type=int, choices=(2,3,5), help='Number of wake cycles')
    parser.add_argument('--final-action', choices=('shutdown','restart'), default='shutdown')
    parser.add_argument('--remove-root', action='store_true', help='Unplug the boot drive during S3 and verify responsive UI and power controls')
    parser.add_argument('--quiet-power', action='store_true', help='Check that the normal boot log omits verbose power diagnostics')
    args = parser.parse_args()
    args.usb_audio |= args.exfat
    args.audio |= args.usb_audio
    if args.remove_root and args.audio:
        parser.error('--remove-root is tested without audio')
    track = '/mnt/470/sleep.mp3' if args.usb_audio else '/sleep.mp3'
    symbols = subprocess.check_output(['nm', '-n', str(smoke.ROOT / 'wyzar')], text=True)
    named_symbols = subprocess.check_output(['nm','-n','-C',str(smoke.ROOT/'wyzar')],text=True)
    with tempfile.TemporaryDirectory(dir=smoke.OUT) as directory:
        work = Path(directory)
        layout_program=work/'report-layout'
        subprocess.run(['clang++','-std=c++20','-pthread','-I.','-iquote','src/core',
                        '-iquote','src/drivers','tests/runtime_report_test.cpp',
                        '-o',str(layout_program)],cwd=smoke.ROOT,check=True)
        entry_size,point_offset,root_offset,size_offset,bytes_offset=map(int,
            subprocess.check_output([str(layout_program),'--layout']).split())
        smoke.IMAGE = work / 'system.img'
        shutil.copyfile(args.image, smoke.IMAGE)
        trace = work / 'trace.log'
        firmware_args = []
        if args.firmware_status:
            prefix = work / 'sleep-status'
            subprocess.run([os.environ.get('IASL', 'iasl'), '-p', str(prefix),
                            str(smoke.ROOT / 'tests/fixtures/sleep_status.asl')], check=True)
            firmware_args = ['-acpitable', f'file={prefix}.aml']
        audio_args = []
        if args.audio:
            from qemu_mp3_test import encode
            song = work / 'sleep.mp3'
            song.write_bytes(encode(24000, 1, 90))
            root = work / 'seed.ext4'
            with smoke.IMAGE.open('r+b') as disk:
                disk.seek(446 + 16 + 8)
                offset = int.from_bytes(disk.read(4), 'little') * 512
                disk.seek(offset)
                with root.open('wb') as part:
                    shutil.copyfileobj(disk, part)
                subprocess.run(['debugfs', '-w', '-R', f'write {song} /sleep.mp3', str(root)], check=True)
                disk.seek(offset)
                with root.open('rb') as part:
                    shutil.copyfileobj(part, disk)
            recording = work / 'output.wav'
            audio_args = ['-audiodev', f'wav,id=audio,path={recording},out.frequency=48000',
                          '-device', 'intel-hda', '-device', 'hda-duplex,audiodev=audio,cad=2']
            if args.usb_audio:
                music_disk = work / 'music.img'
                subprocess.run(['make', '.storage-test/format-fat-fixture'], check=True)
                subprocess.run([smoke.OUT / 'format-fat-fixture', music_disk,
                                'exfat' if args.exfat else 'fat32', song], check=True)
                audio_args += ['-drive', f'if=none,id=music,format=raw,file={music_disk}']
        q = smoke.Qemu(extra_args=('-smp', '4,sockets=1,cores=2,threads=2',
                                   '-global', 'ICH9-LPC.disable_s3=0', '-debugcon', f'file:{trace}', *audio_args, *firmware_args))

        def status_history():
            path = work / 'status-history'
            assert not q.monitor(f'pmemsave 0x80030 12 "{path}"')
            return struct.unpack('<III',path.read_bytes())

        def scalar(name, size=4):
            address = re.search(rf'^([0-9a-f]+) [bBdD] \S*{name}$', symbols, re.M)[1]
            path = work / 'value'
            assert not q.monitor(f'memsave 0x{address} {size} "{path}"')
            return int.from_bytes(path.read_bytes(), 'little')

        def wait(predicate):
            deadline = time.monotonic() + 60
            while not predicate():
                assert time.monotonic() < deadline, trace.read_text()
                time.sleep(.15)

        def check_power_log(missing=False):
            if not args.quiet_power:
                return
            address=re.search(r'^([0-9a-f]+) [bBdD] g_klog_buffer$',symbols,re.M)[1]
            path=work/'power-boot.log'
            assert not q.monitor(f'memsave 0x{address} {scalar("g_klog_pos",8)} "{path}"')
            log=path.read_text(errors='replace')
            for marker in ('HKEY: setup begin','Wake EC monitor:',
                           'Audio: pin NID','Audio: codec vendor/device',
                           'Audio: deferred multimedia make code',
                           's3: keyboard typematic initialization verified',
                           's3: all secondary CPUs verified'):
                assert marker not in log, f'Verbose power log leaked: {marker}'
            if missing:
                assert 'System drive missing or changed after wake.' in log

        def key(name):
            assert not q.monitor(f'sendkey {name} 70')
            time.sleep(.25)

        def check_report_mount():
            def address(name):
                return int(re.search(r'^([0-9a-f]+) [bBdD] '+re.escape(name)+r'$',named_symbols,re.M)[1],16)
            def memory(start,length):
                path=work/'report-memory'
                assert not q.monitor(f'memsave 0x{start:x} {length} "{path}"')
                return path.read_bytes()
            report=address('battery_acpi::published_report')
            def size():return int.from_bytes(memory(report+size_offset,8),'little')
            wait(lambda: 0<size()<=8192)
            count=int.from_bytes(memory(address('vfs_mount_count'),4),'little')
            assert 0<count<=16
            mounts=memory(address('vfs_mounts'),count*entry_size)
            roots=[int.from_bytes(mounts[i*entry_size+root_offset:i*entry_size+root_offset+8],'little')
                   for i in range(count)]
            assert report in roots, 'Published battery report lost its mount during disk-root selection'
            content=memory(report+bytes_offset,size())
            assert content.startswith(b'Wyzar battery report v1\n')
            assert b'last_update_report_cpu_us=' in content

        try:
            time.sleep(5)
            if not args.normal_boot:
                key('end')  # Multicore + full graphics diagnostic entry
                key('ret')
            wait(lambda: 'runtime ready' in trace.read_text())
            if args.normal_boot:
                assert 'default boot profile selected' in trace.read_text()
            wait(lambda: scalar('g_terminal_shell_ready', 1) and scalar('g_smp_compositor_cpu'))
            cpu = scalar('g_smp_compositor_cpu')
            pid = scalar('g_terminal_shell_pid')
            assert scalar('g_smp_online_cpus') == 4
            assert scalar('ps2_typematic_verified') == 1, 'Boot repeat setting was not acknowledged'
            q.type('write /home/wake.txt before\n', .5)
            check_power_log()
            check_report_mount()
            if args.usb_audio:
                q.command('device_add', {'driver':'usb-storage','drive':'music','id':'musicstick','bus':'xhci.0'})
                wait(lambda: scalar('fat_volume_count') > 0)
            if args.audio:
                def verify_sound():
                    # Exclude buffered samples from before this observation.
                    start = recording.stat().st_size + 65536
                    wait(lambda: recording.stat().st_size >= start + 96000)
                    with recording.open('rb') as wav:
                        wav.seek(start)
                        samples = struct.iter_unpack('<h', wav.read(96000))
                        assert sum(abs(value) > 300 for value, in samples) > 4000
                q.type(f'play {track}\n', 0)
                wait(lambda: scalar('pcm_ownerE'))
                owner = scalar('pcm_ownerE')
                verify_sound()
            cycles = 1 if args.remove_root else args.cycles or (3 if args.audio else 2)
            history = 0
            for cycle in range(1, cycles + 1):
                if args.audio and cycle == 3:
                    key('ctrl-c')
                    wait(lambda: not scalar('pcm_ownerE'))
                if args.power_button and cycle == 1:
                    q.command('system_powerdown')
                else:
                    for name in ('meta_l', 'tab', 'tab', 'ret'):
                        key(name)
                    assert scalar('g_menu_power_open', 1)
                    key('ret')
                wait(lambda: q.command('query-status')['status'] == 'suspended')
                assert trace.read_text().count('PS/2 firmware handoff cleanup verified') == cycle
                if args.firmware_status:
                    history = ((history << 4) | 3) & 0xffffffff
                    actual=status_history()
                    assert actual == (history,2*cycle-1,3), ('Sleeping _SST history/count/argument',actual,cycle)
                if args.remove_root:
                    q.command('device_del', {'id':'bootstick'})
                    wait(lambda: 'bootstick' not in q.monitor('info qtree'))
                q.command('system_wakeup')
                for marker in ('all secondary CPUs verified', 'compositor presented on its secondary CPU',
                               'live desktop resumed'):
                    wait(lambda: trace.read_text().count(marker) == cycle)
                for marker in ('keyboard typematic initialization verified',
                               'keyboard indicator initialization verified'):
                    assert trace.read_text().count(marker) == cycle, f'Missing handshake: {marker}'
                if args.firmware_status:
                    history = ((history << 4) | 1) & 0xffffffff
                    actual=status_history()
                    assert actual == (history,2*cycle,1), ('Working _SST history/count/argument',actual,cycle)
                assert scalar('g_smp_compositor_cpu') == cpu
                assert scalar('g_smp_online_cpus') == 4
                assert scalar('ps2_typematic_verified') == cycle + 1, 'Repeat setting was not restored on wake'
                assert scalar('g_terminal_shell_pid') == pid
                check_report_mount()
                if args.remove_root:
                    wait(lambda: 'system disk missing; desktop remains available' in trace.read_text())
                    assert not scalar('g_sleep_available',1)
                    check_power_log(missing=True)
                    # Exercise PS/2 input and new frames after the failed
                    # verification, then power off through the resident UI.
                    frame=scalar('g_compositor_frame',8)
                    key('meta_l')
                    wait(lambda: scalar('g_menu_open',1))
                    wait(lambda: scalar('g_compositor_frame',8)>frame)
                    key('esc')
                    wait(lambda: not scalar('g_menu_open',1))
                    for name in ('meta_l','tab','tab','ret'):
                        key(name)
                    assert scalar('g_menu_power_open',1)
                    # Disabled Sleep is skipped when the power menu opens.
                    assert scalar('g_menu_power_selected') == 1
                    if args.final_action == 'restart':
                        key('down')
                    key('ret')
                    assert q.proc.wait(timeout=20) == 0
                    break
                if args.usb_audio:
                    assert trace.read_text().count('verified and restored external USB disk') == cycle
                if args.audio:
                    if cycle == 3:
                        q.type(f'play {track}\n', 0)
                        wait(lambda: scalar('pcm_ownerE'))
                        owner = scalar('pcm_ownerE')
                    verify_sound()
                    assert scalar('pcm_ownerE') == owner
                    level=scalar('g_audio_mixer')
                    key('volumedown')
                    wait(lambda: scalar('g_audio_mixer') == level-10)
                    key('volumeup')
                    wait(lambda: scalar('g_audio_mixer') == level)
                    key('audiomute')
                    wait(lambda: scalar('g_audio_mixer', 5) >> 32 == 1)
                    key('audiomute')
                    wait(lambda: scalar('g_audio_mixer', 5) >> 32 == 0)
                    if cycle == 2 and args.usb_audio:
                        # Keep the same file open past the decoder's read-ahead.
                        for _ in range(12):
                            time.sleep(1)
                            assert scalar('pcm_ownerE') == owner
                        verify_sound()
                else:
                    q.type('append /home/wake.txt -after\n', .5)
                check_power_log()
            if args.audio:
                key('ctrl-c')
                wait(lambda: not scalar('pcm_ownerE'))
                q.type('append /home/wake.txt -resumed\n', .5)
            if not args.remove_root:
                q.type(args.final_action+'\n', 0)
                assert q.proc.wait(timeout=20) == 0
        finally:
            if q.proc.poll() is None:
                q.close()

        root = work / 'root.img'
        with smoke.IMAGE.open('rb') as disk, root.open('wb') as partition:
            disk.seek(446 + 16 + 8)  # Start LBA of the second MBR partition
            disk.seek(int.from_bytes(disk.read(4), 'little') * 512)
            shutil.copyfileobj(disk, partition)
        subprocess.run(['e2fsck', '-fn', str(root)], check=True, capture_output=True)
        contents = subprocess.check_output(['debugfs', '-R', 'cat /home/wake.txt', str(root)])
        assert contents == (b'before' if args.remove_root else b'before-resumed' if args.audio else b'before'+b'-after'*cycles)
        if args.remove_root:
            print(f'Missing boot drive: desktop/input stayed responsive, Sleep disabled, guest {args.final_action} and filesystem integrity passed.')
            return
        print(f'{cycles} wakes presented on CPU {cpu}, with four CPUs online and verified USB writes.')
        if args.audio:
            print('Verified recorded audio across two active wakes and fresh playback after an idle wake.')
        print(f'Guest {args.final_action} and filesystem integrity passed.')


if __name__ == '__main__':
    main()
