#!/usr/bin/env python3
"""Real Doom + Music Player, independent controls and shared hardware cleanup."""
import argparse
from pathlib import Path
import struct
import subprocess
import time
import wave
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
from qemu_mp3_test import fixtures,encode
from audio_service_probe import AudioServiceProbe
from qemu_doom_test import DoomProbe

def main():
    parser=argparse.ArgumentParser();parser.add_argument('iwad',type=Path);args=parser.parse_args();smoke.OUT.mkdir(exist_ok=True)
    fields=('owner','generation','written','mixed','played','percent','muted','paused')
    helper=smoke.OUT/'shared-audio-layout.cpp';binary=helper.with_suffix('')
    helper.write_text('#include <cstdio>\n#include <cstddef>\n#include "src/drivers/pcm_mixer.h"\nint main(){printf("'+('%zu '*11)+'",sizeof(PcmMixer::Client),offsetof(PcmMixer,streams),offsetof(PcmMixer::Client,samples),'+','.join('offsetof(PcmMixer::Client,'+f+')' for f in fields)+');}')
    subprocess.run(['clang++','-std=c++20','-I.',str(helper),'-o',str(binary)],check=True)
    stride,streams_at,prefix,*offsets=map(int,subprocess.check_output([str(binary)]).split())
    source=smoke.OUT/'shared-launch.cpp';obj=source.with_suffix('.o');elf=source.with_suffix('.elf')
    source.write_text(r'''
static long call(unsigned long n,unsigned long a=0,unsigned long b=0,unsigned long c=0){long r;asm volatile("syscall":"=a"(r):"a"(n),"D"(a),"S"(b),"d"(c):"rcx","r11","memory");return r;}
extern "C" void _start(){long a=call(213,(unsigned long)"/bin/doom.wiz",1);long b=call(216,(unsigned long)"/bin/music_player.wiz",(unsigned long)"/both.mp3");call(60,a>0&&b>0?0:1);for(;;){}}
''')
    subprocess.run(['clang++','-target','x86_64-elf','-ffreestanding','-fno-stack-protector','-fno-pic','-fno-pie','-mno-red-zone','-c',str(source),'-o',str(obj)],check=True)
    subprocess.run(['ld.lld','-nostdlib','-z','max-page-size=0x1000','-Ttext=0x400000','-o',str(elf),str(obj)],check=True)
    smoke.BOOT_ISO=True;smoke.ISO_PATH=fixtures({'shared-launch.elf':elf.read_bytes(),
        'share/doom/freedoom1.wad':args.iwad.read_bytes(),'both.mp3':encode(44100,2,90)})
    recording=smoke.OUT/'shared-apps.wav';recording.unlink(missing_ok=True)
    q=smoke.Qemu(storage=False,extra_args=('-audiodev',f'wav,id=audio,path={recording},out.frequency=48000,out.channels=2,out.format=s16','-device','intel-hda','-device','hda-duplex,audiodev=audio,cad=2'))
    try:
        boot(q,'shared-audio-boot');p=AudioServiceProbe(q)
        def clients():
            result={}
            for i in range(8):
                row=p.read(p.symbols['hda::pcm_clients']+streams_at+i*stride,prefix).to_bytes(prefix,'little')
                values={name:int.from_bytes(row[at:at+(1 if name in ('muted','paused') else 4 if name in ('owner','percent') else 8)],'little') for name,at in zip(fields,offsets)}
                if values['owner']:result[values['owner']]=values
            return result
        def wait(check,message):
            end=time.monotonic()+25
            while time.monotonic()<end:
                if check():return
                time.sleep(.1)
            raise AssertionError(message)
        q.type('run /shared-launch.elf\n',pause=0)
        wait(lambda:len(clients())==2 and all(c['played']>0 for c in clients().values()),'Both apps did not produce/consume PCM')
        game=DoomProbe(p);doom=p.read(game.task,4);state=clients();music=next(pid for pid in state if pid!=doom)
        assert game.value('doom_music_peak')>100 and game.value('doom_music_notes')>0
        a=state[doom]['played'];b=state[music]['played'];time.sleep(.5);state=clients()
        assert state[doom]['played']>a and state[music]['played']>b,'Simultaneous playback stalled'
        master=p.read(p.symbols['g_audio_mixer'],16)
        def key(code):q.monitor('sendkey '+code+' 100');time.sleep(.3)
        key('spc');wait(lambda:clients()[music]['paused'],'Music Player did not pause')
        time.sleep(.2);state=clients();a=state[doom]['played'];b=state[music]['played'];time.sleep(.4);state=clients()
        assert state[music]['played']==b and state[doom]['played']>a,'Pause affected the other app or elapsed counters'
        key('spc');wait(lambda:not clients()[music]['paused'] and clients()[music]['played']>b,'Resume did not retain independent queued audio')
        key('m');wait(lambda:clients()[music]['muted'],'Music app mute failed');time.sleep(.2)
        state=clients();a=state[doom]['played'];b=state[music]['played'];time.sleep(.4);state=clients()
        assert state[doom]['played']>a and state[music]['played']>b and not state[doom]['muted']
        assert p.read(p.symbols['g_audio_mixer'],16)==master,'Per-app mute changed system volume'
        key('m');generation=state[music]['generation'];key('s');wait(lambda:music not in clients(),'Stop retained the music stream')
        a=clients()[doom]['played'];time.sleep(.3);assert clients()[doom]['played']>a,'Stopping Music Player stopped Doom'
        key('spc');wait(lambda:music in clients() and clients()[music]['generation']!=generation,'Music Player could not reopen while Doom played')
        # Locate by executable, using the stable Window prefix also used by the
        # other native UI tests. Geometry is client x/y/w/h; title is above y.
        def window(path):
            n=p.number('g_window_count',4);ptrs=p.read(p.symbols['g_window_list'],n*8).to_bytes(n*8,'little')
            for i in range(n):
                address=int.from_bytes(ptrs[i*8:i*8+8],'little');row=p.read(address,340).to_bytes(340,'little')
                if row[68:324].split(b'\0')[0].decode()==path:return struct.unpack_from('<iiii',row,324)
            raise AssertionError('Missing window '+path)
        def close_app(path):
            x,y,w,h=window(path);th=p.number('g_title_h',4);tx=x+w-th//2;ty=y-th//2
            for _ in range(100):
                dx=tx-p.number('g_mouse_x',4);dy=ty-p.number('g_mouse_y',4)
                if abs(dx)<=1 and abs(dy)<=1:break
                q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.02)
            q.monitor('mouse_button 1');time.sleep(.08);q.monitor('mouse_button 0')
        close_app('/bin/music_player.wiz');wait(lambda:music not in clients(),'Closed Music Player retained audio')
        a=clients()[doom]['played'];time.sleep(.3);assert clients()[doom]['played']>a
        close_app('/bin/doom.wiz');wait(lambda:not clients(),'Closed Doom retained audio');p.assert_idle()
        log=q.capture('shared-audio-complete');assert not any(x in log for x in ('PCM DMA stalled','PCM service deadline missed','PCM descriptor DMA error','PCM hardware FIFO error')),log[-3000:]
    except Exception:
        q.capture('shared-audio-failed');raise
    finally:q.close()
    with wave.open(str(recording),'rb') as f:raw=f.readframes(f.getnframes())
    assert sum(abs(x[0])>300 for x in struct.iter_unpack('<h',raw))>48000,'Shared output was silent/truncated'
    print('PASS: Doom and Music Player play simultaneously; independent pause/mute/counters, stop/reopen, close and idle cleanup; audible shared WAV')

if __name__=='__main__':main()
