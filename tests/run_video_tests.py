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
    from run_doom_tests import names
    memory=OUT/'memory-test'
    subprocess.run(['clang','-std=gnu11','-O1','-g','-no-pie','-fno-builtin','-fsanitize=address,undefined','-I.',
        *['-D'+n+'=doom_rt_'+n for n in names],'tests/video_memory_test.c','-o',str(memory)],cwd=ROOT,check=True)
    subprocess.run([str(memory)],cwd=ROOT,check=True)
    fixed=OUT/'fixed-runtime-test'
    subprocess.run(['clang','-std=gnu11','-O1','-g','-no-pie','-fno-builtin','-fsanitize=address,undefined','-I.',
        *['-D'+n+'=doom_rt_'+n for n in names],'tests/doom_runtime_test.c','-o',str(fixed)],cwd=ROOT,check=True)
    subprocess.run([str(fixed)],cwd=ROOT,check=True)
    # An empty player must not regain maximum playback buffers in launch BSS.
    bss=int(subprocess.check_output(['size','build/video_player.elf'],cwd=ROOT,text=True).splitlines()[1].split()[2])
    assert bss<24*1024*1024,('eager Video Player BSS',bss)
    collect=OUT/'avc-collect'
    subprocess.run(['clang++','-std=c++20','-O1','-no-pie','-fsanitize=address,undefined','-I.','tests/gpu_avc_collect.cpp','-o',str(collect)],cwd=ROOT,check=True)
    subprocess.run([str(collect)],check=True)
    probe=OUT/'avc-probe'
    subprocess.run(['clang++','-std=c++20','-O2','-I.','tests/gpu_avc_probe.cpp','-o',str(probe)],cwd=ROOT,check=True)
    nal=subprocess.check_output([str(probe)])
    pixels=subprocess.check_output([ff,'-v','error','-xerror','-f','h264','-i','-','-pix_fmt','nv12','-f','rawvideo','-'],input=nal)
    subprocess.run([str(probe),'check'],input=pixels,check=True)
    for size in ('720','1080','1088'):
        nal=subprocess.check_output([str(probe),'write',size])
        pixels=subprocess.check_output([ff,'-v','error','-xerror','-f','h264','-i','-','-pix_fmt','nv12','-f','rawvideo','-'],input=nal)
        subprocess.run([str(probe),'check',size],input=pixels,check=True)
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
    baseline=OUT/'baseline.mp4'
    subprocess.run([ff,'-v','error','-y','-f','lavfi','-i','testsrc2=size=320x240:rate=30',
        '-t','2','-c:v','libx264','-profile:v','baseline','-refs','1','-threads','1','-g','30',str(baseline)],check=True)
    for fmt in ('nv12','yuv420p'):
        subprocess.run([ff,'-v','error','-y','-i',str(baseline),'-pix_fmt',fmt,'-f','rawvideo',str(OUT/fmt)],check=True)
    for mode in ('1','2','3','4','7','8'):
        out=OUT/'mixed.yuv'
        subprocess.run([str(binary),str(baseline),'decode',str(out),str(OUT/'nv12'),mode],check=True)
        assert out.read_bytes()==(OUT/'yuv420p').read_bytes()
    for profile in ('main','high'):
        clip=OUT/(profile+'-ip.mp4')
        subprocess.run([ff,'-v','error','-y','-f','lavfi','-i','testsrc2=size=320x240:rate=60',
            '-t','1','-c:v','libx264','-profile:v',profile,'-refs','1','-threads','1','-g','30',
            '-bf','0','-x264-params','weightp=0:cabac=1',str(clip)],check=True)
        for fmt in ('nv12','yuv420p'):
            subprocess.run([ff,'-v','error','-y','-i',str(clip),'-pix_fmt',fmt,'-f','rawvideo',str(OUT/fmt)],check=True)
        subprocess.run([str(binary),str(clip),'decode',str(out),str(OUT/'nv12'),'5' if profile=='main' else '6'],check=True)
        assert out.read_bytes()==(OUT/'yuv420p').read_bytes()
    for name in ('480','720','silent','1080','108060'):
        if name.startswith('1080'):
            clip=OUT/(name+'.mp4')
            rate=60 if name=='108060' else 30
            subprocess.run([ff,'-v','error','-y','-f','lavfi','-i',f'testsrc2=size=1920x1080:rate={rate}',
                '-f','lavfi','-i','sine=frequency=440:sample_rate=48000','-t','1.5','-c:v','libx264',
                '-preset','veryfast','-profile:v','high','-pix_fmt','yuv420p','-g',str(rate),'-bf','2',
                '-c:a','aac','-ac','2',str(clip)],check=True)
        raw=OUT/(name+'.yuv');ref=OUT/(name+'-ref.yuv');clip=OUT/(name+'.mp4')
        subprocess.run([str(binary),str(clip),'decode',str(raw)],check=True)
        subprocess.run([ff,'-v','error','-y','-i',str(clip),'-an','-pix_fmt','yuv420p','-f','rawvideo',str(ref)],check=True)
        import filecmp
        assert filecmp.cmp(raw,ref,shallow=False),f'{name}: decoded pixels differ from reference'
    for name in ('truncated','unsupported'):subprocess.run([str(binary),str(OUT/(name+'.mp4')),'reject'],check=True)
    subprocess.run([str(binary),str(OUT/'72060.mp4'),'decode'],check=True)
    print('PASS: 480p/720p High-profile B-frame video pixels match FFmpeg reference; AAC, silent video, seeks and rejection checks')
if __name__=='__main__':main()
