#!/usr/bin/env python3
"""Native resize/fullscreen/source-detail and visual review in a private ISO."""
import struct
import subprocess
import time
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
from qemu_mp3_test import fixtures as iso_fixtures
from run_video_tests import fixtures,OUT
from qemu_doom_test import DoomProbe
from audio_service_probe import AudioServiceProbe
from run_explorer_tests import save_png

def main():
    fixtures();smoke.OUT.mkdir(exist_ok=True)
    subprocess.run(['make','-j8','wyzar','initrd.tar'],check=True,stdout=subprocess.DEVNULL)
    smoke.BOOT_ISO=True;smoke.ISO_PATH=iso_fixtures({'72060.mp4':(OUT/'72060.mp4').read_bytes()})
    recording=OUT/'ui.wav';recording.unlink(missing_ok=True)
    q=smoke.Qemu(storage=False,extra_args=('-smp','2','-audiodev',f'wav,id=audio,path={recording},out.frequency=48000,out.channels=2,out.format=s16','-device','intel-hda','-device','hda-duplex,audiodev=audio,cad=2'))
    try:
        boot(q,'video-ui-boot');p=AudioServiceProbe(q);q.type('run /bin/video_player.wiz\n',pause=1)
        end=time.monotonic()+40;app=None
        while time.monotonic()<end:
            try:app=DoomProbe(p,'/bin/video_player.wiz','video_player.elf');break
            except AssertionError:time.sleep(.2)
        assert app
        def val(name,size=8):return app.value(name,size)
        def wait(check,label):
            end=time.monotonic()+35
            while time.monotonic()<end:
                if check():return
                time.sleep(.1)
            raise AssertionError((label,canvas(),val('paused',1)))
        def canvas():return struct.unpack_from('<ii',app.read(app.symbols['surface'],16).to_bytes(16,'little'),8)
        def move(x,y):
            for _ in range(120):
                dx=x-p.number('g_mouse_x',4);dy=y-p.number('g_mouse_y',4)
                if abs(dx)<=1 and abs(dy)<=1:return
                q.monitor(f'mouse_move {max(-100,min(100,dx))} {max(-100,min(100,dy))}');time.sleep(.015)
        def click(x,y):move(x,y);q.monitor('mouse_button 1');time.sleep(.05);q.monitor('mouse_button 0');time.sleep(.12)
        def key(k):q.monitor('sendkey '+k+' 60');time.sleep(.25)
        def capture(name):
            q.capture(name);save_png(smoke.OUT/(name+'.ppm'),smoke.OUT/(name+'.png'))
        assert canvas()==(800,520);capture('video-ui-empty')
        click(130,65);key('ctrl-o');q.type('/72060.mp4\n',pause=0)
        wait(lambda:val('video_frames_presented')>=2,'No video');key('spc');wait(lambda:val('paused',1),'Pause failed')
        assert (val('display_width',4),val('display_height',4))==(1280,720),'Video was reduced to a thumbnail'
        frozen=val('video_last_pts');capture('video-ui-windowed')
        maximized=(1024,768-p.number('g_title_h',4)-p.number('g_taskbar_h',4))
        click(828,65);wait(lambda:canvas()==maximized,'Maximize did not adopt native pixels')
        assert val('video_last_pts')==frozen;capture('video-ui-maximized')
        key('f11');wait(lambda:canvas()==(1024,768) and val('fullscreen',1),'Fullscreen did not use the full display')
        capture('video-ui-fullscreen')
        raw=(smoke.OUT/'video-ui-fullscreen.ppm').read_bytes().split(b'\n',3)[3]
        assert raw[(767*1024+2)*3:(767*1024+2)*3+3]==bytes((8,10,16)),'Taskbar remained visible in fullscreen'
        key('esc');wait(lambda:canvas()==maximized and not val('fullscreen',1),'Escape failed to restore maximized bounds')
        click(982,14);wait(lambda:canvas()==(800,520),'Restore lost original bounds')
        # Resize the native canvas, then prove it can re-filter the retained
        # source while paused, without decoding a replacement frame.
        move(869,599);q.monitor('mouse_button 1');time.sleep(.08)
        move(669,479);q.monitor('mouse_button 0');time.sleep(.25)
        wait(lambda:canvas()==(600,400),'Native edge resize failed')
        assert val('video_last_pts')==frozen and val('display_width',4)==1280
        capture('video-ui-compact')
        key('f');wait(lambda:val('fullscreen',1),'F did not enter fullscreen');move(512,300);key('spc')
        wait(lambda:not val('controls_visible',1),'Fullscreen controls did not auto-hide')
        time.sleep(.3)
        capture('video-ui-fullscreen-clean')
        raw=(smoke.OUT/'video-ui-fullscreen-clean.ppm').read_bytes().split(b'\n',3)[3]
        # The test source is colorful here; a drawn arrow contains white and
        # black edge pixels. Check actual scanout, not merely the app's flag.
        cursor_pixels=[raw[(y*1024+x)*3:(y*1024+x)*3+3] for y in range(299,320) for x in range(511,530)]
        assert bytes((255,255,255)) not in cursor_pixels,'Fullscreen pointer remained drawn'
        move(520,310);wait(lambda:val('controls_visible',1),'Movement did not reveal controls')
        key('esc');wait(lambda:canvas()==(600,400),'Fullscreen lost compact restore bounds')
        key('spc');wait(lambda:val('paused',1),'Pause after fullscreen failed')
        click(650,65);wait(lambda:not p.number('hda::pcm_owner',4),'Close retained audio');p.assert_idle()
        print('PASS: empty/loading UI, original 720p source, native maximize/edge resize, fullscreen taskbar/chrome removal, Escape/restored bounds, controls auto-hide/reveal and audio cleanup')
    except Exception:q.capture('video-ui-failed');raise
    finally:q.close()
if __name__=='__main__':main()
