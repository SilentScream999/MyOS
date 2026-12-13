"""Check active and paused Video Player continuity across S3; no Intel GPU claims."""
import argparse
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import time

import qemu_storage_smoke as smoke
from audio_service_probe import AudioServiceProbe
from qemu_doom_test import DoomProbe


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('--normal-boot', action='store_true', help='Use the ordinary entry and seed the clip only into the private test clone')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='e470-video-wake-', dir=smoke.OUT) as directory:
        work = Path(directory)
        smoke.BOOT_ISO = False
        smoke.IMAGE = work / 'system.img'
        shutil.copyfile(args.image, smoke.IMAGE)
        if args.normal_boot:
            clip=smoke.OUT/'e470-video-sleep-test.mp4'
            assert clip.is_file(), 'Generate the original clip with tools/make_e470_video_test.py first'
            partition=work/'root.img'
            with smoke.IMAGE.open('rb') as disk,partition.open('wb') as output:
                disk.seek(446+16+8)
                start=struct.unpack('<I',disk.read(4))[0]*512
                disk.seek(start);shutil.copyfileobj(disk,output)
            subprocess.run(['debugfs','-w','-R',f'write {clip} /home/e470-video-sleep-test.mp4',str(partition)],check=True)
            with smoke.IMAGE.open('r+b') as disk,partition.open('rb') as source:
                disk.seek(start);shutil.copyfileobj(source,disk)
        trace = work / 'wake.log'
        q = smoke.Qemu(extra_args=('-smp', '4', '-global', 'ICH9-LPC.disable_s3=0',
                                   '-debugcon', f'file:{trace}', '-audiodev',
                                   'driver=none,id=audio', '-device', 'intel-hda',
                                   '-device', 'hda-duplex,audiodev=audio,cad=2'))
        def wait(check, message):
            deadline = time.monotonic() + 90
            while not check():
                assert time.monotonic() < deadline, (message, trace.read_text())
                time.sleep(.2)
        def key(name):
            assert not q.monitor(f'sendkey {name} 70')
            time.sleep(.3)
        app = None
        try:
            time.sleep(5)
            if not args.normal_boot:
                key('end'); key('ret')
            wait(lambda: 'runtime ready' in trace.read_text(), 'Boot')
            if args.normal_boot:
                assert 'default boot profile selected' in trace.read_text()
            probe = AudioServiceProbe(q)
            wait(lambda: probe.number('g_terminal_shell_ready', 1), 'Terminal')
            q.type('run /bin/video_player.wiz\n', pause=1)
            deadline = time.monotonic() + 60
            while app is None:
                try:
                    app = DoomProbe(probe, '/bin/video_player.wiz', 'video_player.elf')
                except AssertionError:
                    assert time.monotonic() < deadline, 'Player launch'
                    time.sleep(.2)
            value = lambda name, size=8: app.value(name, size)
            wait(lambda: value('window') != 0, 'Player window')
            # Finding the process precedes window creation. Explicitly focus
            # the player before sending its Open shortcut, as in the UI suite.
            for _ in range(50):
                dx=130-probe.number('g_mouse_x',4);dy=65-probe.number('g_mouse_y',4)
                if abs(dx)<=1 and abs(dy)<=1:break
                q.monitor(f'mouse_move {max(-100,min(100,dx))} {max(-100,min(100,dy))}')
                time.sleep(.03)
            q.monitor('mouse_button 1');time.sleep(.1);q.monitor('mouse_button 0')
            key('ctrl-o')
            q.type('/home/e470-video-sleep-test.mp4\n', pause=0)
            wait(lambda: value('video_frames_presented') >= 3, 'Initial playback')
            for cycle in range(1, 3):
                if cycle == 2:
                    key('spc')
                    wait(lambda: value('paused', 1), 'Pause')
                before = value('video_frames_presented')
                frozen = value('video_last_pts')
                for name in ('meta_l', 'tab', 'tab', 'ret', 'ret'):
                    key(name)
                wait(lambda: q.command('query-status')['status'] == 'suspended', 'Suspend')
                q.command('system_wakeup')
                wait(lambda: trace.read_text().count('live desktop resumed') == cycle, 'Wake')
                assert probe.number('g_smp_online_cpus', 4) == 4
                if cycle == 2:
                    assert value('paused', 1) and value('video_last_pts') == frozen
                    key('spc')
                wait(lambda: value('video_frames_presented') > before + 2, 'Playback after wake')
            # Use the OS power flyout: the player still owns keyboard focus.
            for name in ('meta_l', 'tab', 'tab', 'ret', 'down', 'ret'):
                key(name)
            assert q.proc.wait(timeout=25) == 0
            print('PASS: bundled clip plays from USB; active and paused S3 wakes retain the player, '
                  'four CPUs and continued frame publication (software GPU in QEMU)')
        except Exception:
            q.capture('e470-video-resume-failure')
            if app:
                for name in ('message','path'):
                    print(name, app.read(app.symbols[name],192).to_bytes(192,'little').split(b'\0')[0],flush=True)
                print('frames',app.value('video_frames_presented',8),'paused',app.value('paused',1),flush=True)
            raise
        finally:
            if q.proc.poll() is None:
                q.close()


if __name__ == '__main__':
    main()
