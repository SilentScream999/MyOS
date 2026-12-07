#!/usr/bin/env python3
"""Cold Doom first-paint timing from a private copy of the normal USB image.

Run after make iso with an installed IWAD; default GPU launch tracing must be
enabled. Measurements are QEMU timings, not laptop performance promises.
"""
import sys,time,subprocess,shutil,json,argparse
from pathlib import Path
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
from audio_service_probe import AudioServiceProbe

def main():
    smoke.BOOT_ISO=True;smoke.IMAGE=smoke.OUT/'doom-startup-usb.img'
    parser=argparse.ArgumentParser();parser.add_argument('--label',default='current');args=parser.parse_args()
    smoke.OUT.mkdir(exist_ok=True)
    shutil.copyfile('wyzar-usb.img',smoke.IMAGE)
    helper=smoke.OUT/'doom-launch-layout.cpp';binary=helper.with_suffix('')
    fields=('started','ready','created','painted')
    helper.write_text('#include <cstdio>\n#include <cstddef>\n#include "src/drivers/gpu_launch_trace.h"\nint main(){printf("%zu %zu %zu %zu %zu %zu",sizeof(GpuLaunchTrace),offsetof(GpuLaunchTrace,path),'+','.join('offsetof(GpuLaunchTrace,'+x+')' for x in fields)+');}')
    subprocess.run(['clang++','-std=c++20','-I.',str(helper),'-o',str(binary)],check=True)
    size,path_at,*offsets=map(int,subprocess.check_output([str(binary)]).split())
    q=smoke.Qemu(extra_args=('-audiodev',f'wav,id=audio,path={smoke.OUT}/doom-startup.wav','-device','intel-hda','-device','hda-duplex,audiodev=audio,cad=2'))
    try:
        boot(q,'doom-startup-boot');p=AudioServiceProbe(q);hz=p.number('tsc_hz')
        q.type('run /bin/doom.wiz\n',pause=0)
        end=time.monotonic()+100
        while time.monotonic()<end:
            data=p.read(p.symbols['g_gpu_launches'],32*size).to_bytes(32*size,'little')
            rows=[data[i:i+size] for i in range(0,len(data),size) if data[i+path_at:i+path_at+96].split(b'\0')[0]==b'/bin/doom.wiz']
            if rows:
                ts=[int.from_bytes(rows[-1][off:off+8],'little') for off in offsets]
                if all(ts):break
            time.sleep(.2)
        else:raise AssertionError('Doom did not reach first paint')
        result=dict(zip(('load_ms','schedule_to_window_ms','engine_to_paint_ms'),[round((ts[i+1]-ts[i])*1000/hz,2) for i in range(3)]))
        result['total_ms']=round((ts[-1]-ts[0])*1000/hz,2)
        from qemu_doom_test import DoomProbe
        game=DoomProbe(p)
        for field in ('doom_wad_reads','doom_wad_hits','doom_wad_bytes'):
            if field in game.symbols:result[field]=game.value(field)
        print(result,flush=True);(smoke.OUT/('doom-startup-'+args.label+'.json')).write_text(json.dumps(result))
        q.capture('doom-startup-'+args.label+'-screen')
    finally:q.close()

if __name__ == '__main__':
    main()
