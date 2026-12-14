#!/usr/bin/env python3
"""Native Doom gameplay smoke test. Private diskless ISO; no system drive writes.

Pass a compatible IWAD, e.g. .storage-test/freedoom1.wad. No game data is
downloaded implicitly or checked into the repository.
"""
import argparse
import io
import shutil
import subprocess
import tarfile
import time
import re
import struct
from pathlib import Path
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
from audio_service_probe import AudioServiceProbe
from run_explorer_tests import save_png

class DoomProbe:
    def __init__(self, probe, executable='/bin/doom.wiz', elf='doom.elf'):
        self.p=probe
        source=(smoke.ROOT/'src/core/task.h').read_text()
        start=source.index('enum class TaskState');enum=source[start:source.index('};',start)+2]
        task='struct Task {'+source.split('struct Task {',1)[1].split('\n};',1)[0]+'\n};'
        task=task.replace('pid_t','uint32_t').replace('file*','void*')
        maxfds=re.search(r'#define MAX_FDS (\d+)',source)[1]
        helper=smoke.OUT/'doom-task-layout.cpp';binary=helper.with_suffix('')
        fields=['cr3','next','executable','state']
        helper.write_text('#include <cstdint>\n#include <cstddef>\n#include <cstdio>\n#define MAX_FDS '+maxfds+'\n'+enum+'\n'+task+
            '\nint main(){printf("%zu %zu %zu %zu",'+','.join('offsetof(Task,'+f+')' for f in fields)+');}\n')
        subprocess.run(['clang++',str(helper),'-o',str(binary)],check=True)
        offsets=dict(zip(fields,map(int,subprocess.check_output([str(binary)],text=True).split())))
        head=probe.number('g_task_list');t=head
        for _ in range(256):
            name=probe.read(t+offsets['executable'],256).to_bytes(256,'little').split(b'\0')[0]
            if name==executable.encode():break
            t=probe.read(t+offsets['next'],8)
            if t==head:raise AssertionError('Doom process exited before gameplay')
        self.task=t;self.cr3=probe.read(t+offsets['cr3'],8)
        self.symbols={line.split()[-1]:int(line.split()[0],16) for line in subprocess.check_output(
            ['nm','-n','-C',str(smoke.ROOT/'build'/elf)],cwd=smoke.ROOT,text=True).splitlines() if len(line.split())>=3}
    def read(self,address,size):
        if (address&4095)+size>4096:
            first=4096-(address&4095)
            return self.read(address,first)|(self.read(address+first,size-first)<<(8*first))
        table=self.cr3 & 0x000ffffffffff000
        for shift in (39,30,21,12):
            entry=self.p.read(0xffff800000000000+table+((address>>shift)&511)*8,8)
            assert entry&1,hex(address)
            table=entry&0x000ffffffffff000
        return self.p.read(0xffff800000000000+table+(address&4095),size)
    def value(self,name,size=4):return self.read(self.symbols[name],size)


def fixtures(wad,local_iwad=False):
    subprocess.run(['make', 'wyzar', 'initrd.tar'], cwd=smoke.ROOT, check=True,
                   stdout=subprocess.DEVNULL)
    archive = smoke.OUT / 'doom-initrd.tar'
    with tarfile.open(smoke.ROOT / 'initrd.tar') as source, tarfile.open(archive, 'w', format=tarfile.USTAR_FORMAT) as out:
        for entry in source:
            out.addfile(entry, source.extractfile(entry) if entry.isfile() else None)
        name = 'share/doom/' + wad.name.lower()
        for directory in ('share/doom', 'home', 'home/doom'):
            entry = tarfile.TarInfo(directory); entry.type = tarfile.DIRTYPE; entry.mode = 0o755
            out.addfile(entry)
        data = wad.read_bytes(); entry = tarfile.TarInfo(name); entry.size = len(data)
        out.addfile(entry, io.BytesIO(data))
        if local_iwad:
            entry=tarfile.TarInfo('home/doom/Doom.WAD');entry.size=len(data);out.addfile(entry,io.BytesIO(data))
    tree = smoke.OUT / 'doom-iso-root'
    shutil.copytree(smoke.ROOT / 'iso_root', tree, dirs_exist_ok=True)
    shutil.copyfile(smoke.ROOT / 'wyzar', tree / 'boot/wyzar')
    shutil.copyfile(smoke.ROOT / 'build/init.elf', tree / 'boot/init.elf')
    shutil.copyfile(archive, tree / 'boot/initrd.tar')
    target = smoke.OUT / 'doom-test.iso'
    subprocess.run(['xorriso', '-as', 'mkisofs', '-R', '-J', '-b', 'limine-bios-cd.bin',
                    '-no-emul-boot', '-boot-load-size', '4', '-boot-info-table',
                    '--efi-boot', 'limine-uefi-cd.bin', '-efi-boot-part', '--efi-boot-image',
                    '--protective-msdos-label', str(tree), '-o', str(target)],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return target


def main():
    parser = argparse.ArgumentParser(); parser.add_argument('iwad', type=Path);parser.add_argument('--sound-only',action='store_true');parser.add_argument('--local-iwad',action='store_true')
    args = parser.parse_args(); smoke.OUT.mkdir(exist_ok=True)
    smoke.BOOT_ISO = True; smoke.ISO_PATH = fixtures(args.iwad.resolve(),args.local_iwad)
    recording=smoke.OUT/'doom-output.wav'
    recording.unlink(missing_ok=True)
    q = smoke.Qemu(storage=False, input_devices=True, extra_args=(
        '-audiodev',f'wav,id=audio,path={recording},out.frequency=48000,out.channels=2,out.format=s16',
        '-device', 'intel-hda', '-device', 'hda-duplex,audiodev=audio,cad=2'))
    try:
        boot(q, 'doom-boot'); probe = AudioServiceProbe(q)
        terminal_id=probe.number('g_focused_win_id',4)
        q.type('run /bin/doom.wiz\n', pause=4)
        # Shell-origin GUI launches preserve focus until the user activates them.
        def move(x,y):
            for _ in range(100):
                dx=x-probe.number('g_mouse_x',4);dy=y-probe.number('g_mouse_y',4)
                if abs(dx)<=1 and abs(dy)<=1:return
                q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.025)
            raise AssertionError('Pointer did not reach target')
        move(300,75)
        q.monitor('mouse_button 1');time.sleep(.1);q.monitor('mouse_button 0');time.sleep(.3)
        game=DoomProbe(probe)
        if args.local_iwad:
            selected=game.read(game.symbols['wad_path'],256).to_bytes(256,'little').split(b'\0')[0]
            assert selected==b'/home/doom/Doom.WAD',('Local mixed-case WAD did not win',selected)
        time.sleep(2)
        assert game.value('doom_music_notes')>0 and game.value('doom_music_peak')>100,'Title music was not synthesized'
        assert game.value('gm_loaded')==1,'Bundled General MIDI sound bank did not load'
        title_songs=game.value('doom_music_songs');title_notes=game.value('doom_music_notes')
        def audio_stats(stage):
            print(stage,{name:game.value(name) for name in ('doom_sound_max_gap_ms','doom_sound_max_mix_ms','doom_sound_recoveries','doom_music_notes')},flush=True)
        audio_stats('title')
        q.capture('doom-title')
        def key(code, ms=250):
            assert not q.monitor(f'sendkey {code} {ms}'); time.sleep(ms/1000+.5)
        if not game.value('menuactive'):key('esc')
        for _ in range(5):
            key('ret')
            if game.value('gamestate')==0 and not game.value('demoplayback') and not game.value('menuactive'):break
        time.sleep(3)
        assert game.value('gamestate')==0 and not game.value('demoplayback'), 'New game did not enter a level'
        before=(game.value('viewx'),game.value('viewy'))
        q.capture('doom-level')
        key('w', 800)
        assert (game.value('viewx'),game.value('viewy'))!=before,'Held W did not move player'
        assert not game.read(game.symbols['gamekeydown']+0xad*4,4),'W release left movement held'
        angle=game.value('viewangle');key('right',400)
        assert game.value('viewangle')!=angle,'Held arrow did not turn player'
        key('ctrl',500)
        assert game.value('doom_sound_started')>0 and game.value('doom_sound_peak')>100,'Sound effects were not decoded and mixed'
        assert game.value('doom_music_songs')>title_songs and game.value('doom_music_notes')>title_notes,'Level music did not replace the title track'
        audio_stats('level')
        if args.sound_only:return
        saved=(game.value('viewx'),game.value('viewy'))
        key('f2');key('ret')
        for code in ('t','e','s','t','ret'):key(code)
        assert not game.value('menuactive') and not game.value('savegame_error'),'Save did not complete'
        key('f2')
        text=game.read(game.symbols['savegamestrings'],24).to_bytes(24,'little').split(b'\0')[0]
        assert text.lower()==b'test',('Saved slot was not readable',text)
        key('esc');key('w',400);key('f3');key('ret');time.sleep(1)
        assert (game.value('viewx'),game.value('viewy'))==saved,'Load did not restore player position'
        q.monitor('sendkey w 2000');time.sleep(.15)
        move(750,150);q.monitor('mouse_button 1');time.sleep(.1);q.monitor('mouse_button 0');time.sleep(.4)
        assert not game.read(game.symbols['gamekeydown']+0xad*4,4),'Focus loss left movement held'
        time.sleep(2)
        move(705,747);q.monitor('mouse_button 1');time.sleep(.1);q.monitor('mouse_button 0');time.sleep(.3)
        move(300,180);q.monitor('mouse_button 1');time.sleep(.1);q.monitor('mouse_button 0');time.sleep(.15)
        assert probe.number('g_relative_win_id',4)==probe.number('g_focused_win_id',4),'Click did not capture pointer'
        angle=game.value('viewangle');pointer=(probe.number('g_mouse_x',4),probe.number('g_mouse_y',4))
        for _ in range(24):q.monitor('mouse_move 80 0');time.sleep(.02)
        time.sleep(.2)
        assert game.value('viewangle')!=angle,'Relative pointer motion did not turn player'
        assert (probe.number('g_mouse_x',4),probe.number('g_mouse_y',4))==pointer,'Captured pointer reached desktop edges'
        assert probe.number('g_relative_x')>=1920,'Raw relative counts were clamped or consumed by clock snapshots'
        key('esc');assert probe.number('g_relative_win_id',4)==0xffffffff,'Escape did not release pointer'
        key('esc');q.monitor('mouse_button 1');time.sleep(.1);q.monitor('mouse_button 0');time.sleep(.2)
        assert probe.number('g_relative_win_id',4)!=0xffffffff,'Recapture failed'
        key('meta_l');assert probe.number('g_relative_win_id',4)==0xffffffff,'Desktop menu did not release pointer'
        key('meta_l')
        q.capture('doom-play')
        save_png(smoke.OUT/'doom-play.ppm', smoke.OUT/'doom-play.png')
        assert probe.number('hda::pcm_owner', 4)>0, 'Doom did not retain PCM output'
        assert probe.read(probe.symbols['hda::pcm']+8,8)>0, 'No game PCM consumed'
        log=q.capture('doom-game-log')
        assert not any(s in log for s in ('PCM underrun','PCM service deadline missed','PCM DMA stalled')),log[-3000:]
        old_pid=probe.read(game.task,4)
        move(699,75);q.monitor('mouse_button 1');time.sleep(.1);q.monitor('mouse_button 0');time.sleep(.5)
        assert probe.number('hda::pcm_owner',4)==0,'Close retained PCM ownership'
        # QEMU's WAV backend reopens/truncates the output on a new codec stream.
        # Preserve gameplay audio before the relaunch starts a silent title scene.
        recorded=recording.read_bytes()
        assert recorded[:4]==b'RIFF' and recorded[36:40]==b'data'
        assert any(abs(v[0])>100 for v in struct.iter_unpack('<h',recorded[44:len(recorded)&~1])), 'Gameplay PCM was entirely silent'
        (smoke.OUT/'doom-gameplay.wav').write_bytes(recorded)
        if probe.number('g_focused_win_id',4)!=terminal_id:
            move(440,747);q.monitor('mouse_button 1');time.sleep(.1);q.monitor('mouse_button 0')
        key('ret') # discard any held-W text delivered after switching focus
        q.type('run /bin/doom.wiz\n',pause=3)
        again=DoomProbe(probe)
        assert probe.read(again.task,4)>old_pid, 'Relaunch did not start a fresh process'
        assert probe.number('hda::pcm_owner',4)>0,'Relaunch could not acquire PCM'
        move(699,75);q.monitor('mouse_button 1');time.sleep(.1);q.monitor('mouse_button 0');time.sleep(.5)
        assert probe.number('hda::pcm_owner',4)==0,'Relaunch close retained PCM'
        assert q.command('query-status')['running']
    except Exception:
        if 'game' in locals():
            print({name:game.value(name) for name in ('doom_sound_max_gap_ms','doom_sound_max_mix_ms','doom_sound_recoveries','doom_music_notes','doom_music_peak')},flush=True)
        q.capture('doom-failure')
        save_png(smoke.OUT/'doom-failure.ppm',smoke.OUT/'doom-failure.png')
        raise
    finally:
        q.close()
    print('PASS: native Doom level, held movement/release, focus loss, mouse/keyboard turning, save/load, audible PCM and close/relaunch cleanup')


if __name__ == '__main__':
    main()
