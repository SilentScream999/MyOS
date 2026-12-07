#!/usr/bin/env python3
"""Native MP4 playback, shared audio, UI controls and cleanup in a private ISO."""
from pathlib import Path
import argparse
import struct
import time
import subprocess
import wave
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
from qemu_mp3_test import fixtures as iso_fixtures,encode
from run_video_tests import fixtures,OUT
from qemu_doom_test import DoomProbe
from audio_service_probe import AudioServiceProbe

def main():
    parser=argparse.ArgumentParser();parser.add_argument('--clip',choices=('480','720','72060','silent'),default='480');parser.add_argument('--shared',action='store_true');parser.add_argument('--cpus',type=int,default=2,choices=(1,2,4),help='Use a separate compositor CPU, as on the ThinkPad');args=parser.parse_args()
    fixtures();smoke.OUT.mkdir(exist_ok=True)
    subprocess.run(['make','-j8','wyzar','initrd.tar'],cwd=smoke.ROOT,check=True,stdout=subprocess.DEVNULL)
    launch=OUT/'launch.c';obj=OUT/'launch.o';elf=OUT/'launch.elf'
    music='call(216,(long)"/bin/music_player.wiz",(long)"/shared.mp3");call(35,300,0);' if args.shared else ''
    launch.write_text('static long call(long n,long a,long b){long r;asm volatile("syscall":"=a"(r):"a"(n),"D"(a),"S"(b),"d"(0L):"rcx","r11","memory");return r;}\nvoid _start(){'+music+'long p=call(216,(long)"/bin/video_player.wiz",(long)"/'+args.clip+'.mp4");call(60,p>0?0:1,0);for(;;){}}')
    subprocess.run(['clang','-target','x86_64-elf','-ffreestanding','-fno-stack-protector','-fno-pie','-mno-red-zone','-c',str(launch),'-o',str(obj)],check=True)
    subprocess.run(['ld.lld','-nostdlib','-Ttext=0x400000','-o',str(elf),str(obj)],check=True)
    files={name+'.mp4':(OUT/(name+'.mp4')).read_bytes() for name in ('480','720','72060','silent','unsupported','truncated')};files['video-launch.elf']=elf.read_bytes()
    if args.shared:files['shared.mp3']=encode(44100,2,90)
    smoke.BOOT_ISO=True;smoke.ISO_PATH=iso_fixtures(files)
    recording=OUT/('native-'+args.clip+'.wav');recording.unlink(missing_ok=True)
    q=smoke.Qemu(storage=False,extra_args=('-smp',str(args.cpus),'-audiodev',f'wav,id=audio,path={recording},out.frequency=48000,out.channels=2,out.format=s16','-device','intel-hda','-device','hda-duplex,audiodev=audio,cad=2'))
    try:
        boot(q,'video-boot');p=AudioServiceProbe(q)
        q.type('run /video-launch.elf\n',pause=0)
        end=time.monotonic()+30;app=None
        while time.monotonic()<end:
            try:app=DoomProbe(p,'/bin/video_player.wiz','video_player.elf');break
            except AssertionError:time.sleep(.2)
        assert app,'Video Player did not launch'
        def val(name,size=8):return app.value(name,size)
        def snapshot(names):
            addresses={name:app.symbols[name] for name in names};base=min(addresses.values());size=max(addresses.values())-base+8
            assert size<4096,'Timing counters must remain a compact snapshot'
            raw=app.read(base,size).to_bytes(size,'little')
            return {name:int.from_bytes(raw[at-base:at-base+8],'little') for name,at in addresses.items()}
        def wait(check,message,seconds=30):
            end=time.monotonic()+seconds
            while time.monotonic()<end:
                if check():return
                time.sleep(.1)
            text=app.read(app.symbols['message'],192).to_bytes(192,'little').split(b'\0')[0]
            raise AssertionError((message,text, {name:val(name) for name in ('video_frames_decoded','video_frames_presented','position','video_max_decode_ms','video_max_convert_ms','video_max_render_ms','video_max_read_ms','video_audio_starvations','video_max_publish_gap_ms')}))
        def move(x,y):
            for _ in range(100):
                dx=x-p.number('g_mouse_x',4);dy=y-p.number('g_mouse_y',4)
                if abs(dx)<=1 and abs(dy)<=1:break
                q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.015)
        def click(x,y):move(x,y);q.monitor('mouse_button 1');time.sleep(.08);q.monitor('mouse_button 0');time.sleep(.1)
        def key(code):q.monitor('sendkey '+code+' 70');time.sleep(.25)
        wait(lambda:val('video_frames_presented')>=4,'No native video frames')
        # Read both clocks in one memory dump. Separate page-table/QMP round
        # trips let the guest run between reads and invent an apparent offset.
        a=app.symbols['video_last_pts'];b=app.symbols['video_clock_position'];base=min(a,b)
        clocks=app.read(base,max(a,b)-base+8).to_bytes(max(a,b)-base+8,'little')
        pts=int.from_bytes(clocks[a-base:a-base+8],'little',signed=True);clock=int.from_bytes(clocks[b-base:b-base+8],'little',signed=True)
        print('Native video/audio clock:',pts,clock,flush=True)
        print('Initial timing:',snapshot(('video_frames_decoded','video_frames_presented','video_frames_published','video_max_decode_ms','video_max_convert_ms','video_max_render_ms','video_max_read_ms','video_audio_starvations')),flush=True)
        assert abs(pts-clock)<200,('Video is not following the audio clock',pts,clock)
        assert bool(p.number('hda::pcm_owner',4))==(args.shared or args.clip!='silent'),'Unexpected shared PCM ownership'
        music_owner=p.number('hda::pcm_owner',4) if args.shared else 0
        if args.shared:assert music_owner!=p.read(app.task,4),'Music Player did not retain its independent stream'
        click(130,65);key('spc');wait(lambda:val('paused',1),'Pause did not apply')
        time.sleep(.2);before=val('position');time.sleep(.5);assert val('position')==before,'Paused position advanced'
        key('right');wait(lambda:val('seek_target')>0,'Seek did not run')
        assert val('paused',1),'Seeking lost pause state'
        # Seek via the timeline to a middle point and resume.
        click(350,531);wait(lambda:val('seek_target')<val('duration')-100,'Timeline seek failed');key('spc');wait(lambda:not val('paused',1),'Resume failed')
        wait(lambda:val('video_frames_presented')>=8,'Playback did not resume after seeking')
        key('m');assert val('muted',1),'App mute failed';key('m')
        q.capture('video-playing')
        wait(lambda:val('ended',1),'Video did not reach EOF',45)
        stats=snapshot(('video_audio_starvations','video_max_decode_ms','video_max_convert_ms','video_max_render_ms','video_max_present_gap_ms','video_max_publish_gap_ms','video_max_av_lag_ms','video_frames_published','video_read_misses','video_read_hits','video_max_read_ms'))
        print('Continuity:',stats,flush=True)
        assert stats['video_audio_starvations']==0,('Audio starvation',stats)
        assert stats['video_max_publish_gap_ms']<250,('Repeated presentation stalls',stats)
        key('spc');wait(lambda:not val('ended',1) and val('video_frames_presented')>8,'Replay failed')
        click(850,65)
        if args.shared:
            assert p.number('hda::pcm_owner',4)==music_owner,'Closing Video Player stopped Music Player'
            before=p.read(p.symbols['hda::pcm']+8,8);time.sleep(.4)
            assert p.read(p.symbols['hda::pcm']+8,8)>before,'Music Player stopped consuming PCM after video closed'
            click(806,86)
        wait(lambda:p.number('hda::pcm_owner',4)==0,'Close retained audio stream');p.assert_idle()
        log=q.capture('video-complete');assert not any(s in log for s in ('Kernel stack overflow','PCM DMA stalled','PCM hardware FIFO error')),log[-3000:]
    except Exception:q.capture('video-failed');raise
    finally:q.close()
    if args.clip!='silent':
        with wave.open(str(recording),'rb')as f:raw=f.readframes(f.getnframes())
        assert sum(abs(v[0])>100 for v in struct.iter_unpack('<h',raw))>1000,'AAC WAV was silent'
    print('PASS:',args.clip,'native MP4 frames, audio clock, pause, seeking, mute, EOF/replay and close/idle cleanup')
if __name__=='__main__':main()
