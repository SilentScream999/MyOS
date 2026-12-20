"""Generate original, small media files and exercise the native browser adapters."""
from pathlib import Path
import os
import subprocess
from run_video_tests import encoder

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'.storage-test/browser/media'

def fixtures():
    OUT.mkdir(parents=True,exist_ok=True)
    ff=encoder()
    for name,args in [
        ('clip.mp4',['-f','lavfi','-i','testsrc2=size=160x90:rate=15','-f','lavfi','-i','sine=frequency=440:sample_rate=44100',
                     '-c:v','libx264','-profile:v','baseline','-pix_fmt','yuv420p','-threads','1','-c:a','aac','-ac','2','-movflags','+faststart']),
        ('tone.m4a',['-f','lavfi','-i','sine=frequency=440:sample_rate=48000','-c:a','aac','-ac','2']),
        ('tone.mp3',['-f','lavfi','-i','sine=frequency=440:sample_rate=44100','-c:a','libmp3lame','-b:a','128k']),
        ('tone.wav',['-f','lavfi','-i','sine=frequency=440:sample_rate=32000','-c:a','pcm_s16le'])]:
        subprocess.run([ff,'-v','error','-y',*args,'-t','2',str(OUT/name)],check=True)

def main():
    fixtures()
    binary=OUT/'decode-test'
    # Reuse the same pinned codec objects; the adapter and demux wrapper are sanitized.
    objects=[p for p in (ROOT/'build/video/third_party/ffmpeg').rglob('*.o')]
    assert objects,'Build build/browser/libbrowser-av.a first'
    subprocess.run(['clang','-std=c17','-D_GNU_SOURCE','-Dhidden=','-D_POSIX_C_SOURCE=200809L','-O1','-g','-no-pie',
                    '-fsanitize=address,undefined','-ffunction-sections','-fdata-sections','-Wl,--gc-sections',
                    '-I.','-Ithird_party/ffmpeg','tests/browser_media_decode_test.c',
                    'user/browser/webcore/MediaDecode.c','user/video/media.c','user/video/ffplatform.c',
                    *map(str,(ROOT/'third_party/musl-math/src/time').glob('*.c')),
                    *map(str,objects),'-lm','-o',str(binary)],cwd=ROOT,check=True)
    for name,video in [('clip.mp4',1),('tone.m4a',0),('tone.mp3',0),('tone.wav',0)]:
        subprocess.run([str(binary),str(OUT/name),str(video)],cwd=ROOT,check=True)

if __name__=='__main__':main()
