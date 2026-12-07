#!/usr/bin/env python3
"""Original synthetic clips; decoder correctness and malformed-input coverage."""
from pathlib import Path
import os
import shutil
import subprocess
ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'.storage-test/video'
def encoder():
    value=os.environ.get('VIDEO_FFMPEG') or shutil.which('ffmpeg')
    if not value:
        value=next(iter((ROOT/'.storage-test/media-port').glob('ffmpeg-*-amd64-static/ffmpeg')),None)
    if not value:raise SystemExit('Set VIDEO_FFMPEG to a host ffmpeg executable (with libx264) to generate original test clips.')
    return str(value)
def fixtures():
    OUT.mkdir(parents=True,exist_ok=True);ff=encoder()
    for name,size,rate,seconds,audio in [('480','854x480',44100,4,True),('720','1280x720',48000,3,True),('72060','1280x720',48000,10,True),('silent','640x360',48000,3,False)]:
        path=OUT/(name+'.mp4')
        if path.exists():continue
        args=[ff,'-v','error','-y','-f','lavfi','-i',f'testsrc2=size={size}:rate={60 if name=="72060" else 30}']
        if audio:args+=['-f','lavfi','-i',f'sine=frequency=440:sample_rate={rate}']
        args+=['-t',str(seconds),'-c:v','libx264','-preset','fast','-profile:v','high','-pix_fmt','yuv420p','-g','30','-bf','2']
        if audio:args+=['-c:a','aac','-ac','2','-b:a','128k']
        args+=['-movflags','+faststart',str(path)];subprocess.run(args,check=True)
    bad=OUT/'unsupported.mp4'
    if not bad.exists():subprocess.run([ff,'-v','error','-y','-f','lavfi','-i','color=size=64x64:rate=10','-t','1','-c:v','mpeg4',str(bad)],check=True)
    (OUT/'truncated.mp4').write_bytes((OUT/'480.mp4').read_bytes()[:128])
    return ff
def main():
    ff=fixtures();subprocess.run(['make','-j8','video_player.elf'],cwd=ROOT,check=True,stdout=subprocess.DEVNULL)
    objs=sorted((ROOT/'build/video/third_party').rglob('*.o'))
    binary=OUT/'decode-test'
    schedule=OUT/'schedule-test'
    pixels=OUT/'pixels-test'
    subprocess.run(['clang++','-std=c++20','-O1','-g','-no-pie','-fsanitize=address,undefined','-I.','tests/video_pixels_test.cpp','-o',str(pixels)],cwd=ROOT,check=True)
    subprocess.run([str(pixels)],cwd=ROOT,check=True)
    view=OUT/'view-test'
    subprocess.run(['clang++','-std=c++20','-O1','-g','-no-pie','-fsanitize=address,undefined','-I.','tests/video_view_test.cpp','-o',str(view)],cwd=ROOT,check=True)
    subprocess.run([str(view)],cwd=ROOT,check=True)
    subprocess.run(['clang++','-std=c++20','-O1','-g','-no-pie','-fsanitize=address,undefined','-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-I.','tests/video_schedule_test.cpp','-o',str(schedule)],cwd=ROOT,check=True)
    subprocess.run([str(schedule)],cwd=ROOT,check=True)
    subprocess.run(['clang','-std=c17','-D_POSIX_C_SOURCE=200809L','-O1','-g','-no-pie','-fsanitize=address,undefined','-I.','-Ithird_party/ffmpeg',
        'tests/video_decode_test.c','user/video/media.c','user/video/ffplatform.c',*[str(p) for p in objs],'-o',str(binary)],cwd=ROOT,check=True)
    for name in ('480','720','silent'):
        raw=OUT/(name+'.yuv');ref=OUT/(name+'-ref.yuv');clip=OUT/(name+'.mp4')
        subprocess.run([str(binary),str(clip),'decode',str(raw)],check=True)
        subprocess.run([ff,'-v','error','-y','-i',str(clip),'-an','-pix_fmt','yuv420p','-f','rawvideo',str(ref)],check=True)
        assert raw.read_bytes()==ref.read_bytes(),f'{name}: decoded pixels differ from reference'
    for name in ('truncated','unsupported'):subprocess.run([str(binary),str(OUT/(name+'.mp4')),'reject'],check=True)
    subprocess.run([str(binary),str(OUT/'72060.mp4'),'decode'],check=True)
    print('PASS: 480p/720p High-profile B-frame video pixels match FFmpeg reference; AAC, silent video, seeks and rejection checks')
if __name__=='__main__':main()
