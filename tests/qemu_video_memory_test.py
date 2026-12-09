#!/usr/bin/env python3
"""Empty Video Player launch/close accounting, private 1080p USB guest."""
import json
import struct
import sys
import time
from pathlib import Path
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
from audio_service_probe import AudioServiceProbe
from qemu_doom_test import DoomProbe
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from image_io import copy_sparse

def main():
    smoke.OUT.mkdir(exist_ok=True)
    source=smoke.ROOT/'wyzar-usb.img'
    smoke.IMAGE=smoke.OUT/'video-memory-test.img'
    with source.open('rb') as src,smoke.IMAGE.open('wb') as dst:
        copy_sparse(src,dst,source.stat().st_size)
    smoke.BOOT_ISO=False
    q=smoke.Qemu(resolution=(1920,1080))
    try:
        boot(q,'video-memory-boot');time.sleep(2)
        p=AudioServiceProbe(q)
        def raw(address,size):
            target=smoke.OUT/'video-memory-state.bin'
            assert not q.monitor(f'memsave 0x{address:x} {size} "{target}"')
            return target.read_bytes()
        def windows():
            q.command('stop')
            try:
                result={};count=int.from_bytes(raw(p.symbols['g_window_count'],4),'little')
                for pointer in struct.unpack('<'+'Q'*count,raw(p.symbols['g_window_list'],count*8)):
                    if pointer:
                        data=raw(pointer,344)
                        result[data[4:68].split(b'\0')[0].decode()]=struct.unpack_from('<4i',data,324)
                return result
            finally:q.command('cont')
        def wait(check,label):
            end=time.monotonic()+35
            while time.monotonic()<end:
                result=check()
                if result:return result
                time.sleep(.15)
            raise AssertionError(label+' timed out: '+q.capture('video-memory-failed')[-2000:])
        def used():
            count=p.number('pmm_region_count',4);current=p.number('pmm_cur_region',4)
            data=p.read(p.symbols['pmm_regions'],count*16).to_bytes(count*16,'little')
            regions=struct.unpack('<'+'Q'*2*count,data)
            free=p.number('pmm_free_count')*4096+sum(regions[i*2+1]-regions[i*2] for i in range(current,count))
            return p.number('total_usable_ram')-free
        def close():
            x,y,w,h=windows()['Video Player'];title=p.number('g_title_h',4)
            target=(x+w-max(2,title//10)-(title+8)//2,y-title//2)
            for _ in range(80):
                dx=target[0]-p.number('g_mouse_x',4);dy=target[1]-p.number('g_mouse_y',4)
                if not dx and not dy:break
                q.monitor(f'mouse_move {max(-90,min(90,dx))} {max(-90,min(90,dy))}')
                time.sleep(.05)
            else:raise AssertionError('Pointer did not reach player close control')
            time.sleep(.15)
            q.monitor('mouse_button 1');time.sleep(.08);q.monitor('mouse_button 0')
            wait(lambda:'Video Player' not in windows(),'player close');time.sleep(3)
        baseline=used();results={'boot_mib':round(baseline/1048576,2)}
        previous=baseline
        for cycle in range(2):
            q.type('run /bin/video_player.wiz\n',pause=1)
            wait(lambda:'Video Player' in windows(),'empty player');time.sleep(2)
            app=DoomProbe(p,'/bin/video_player.wiz','video_player.elf')
            for name in ('read_blocks','displayed','staging','rgba_capacity','heap_committed'):
                assert app.value(name,8)==0,('empty player committed playback memory',name)
            opened=used();delta=opened-previous
            assert delta<48*1048576,('empty player RAM regression',delta)
            close();closed=used()
            assert opened-closed>12*1048576,('player address space retained on exit',opened,closed)
            results[f'open_{cycle+1}_mib']=round(opened/1048576,2)
            results[f'close_{cycle+1}_mib']=round(closed/1048576,2)
            results[f'launch_{cycle+1}_delta_mib']=round(delta/1048576,2)
            previous=closed
        assert previous-baseline<8*1048576,('repeated empty launches accumulated RAM',results)
        (smoke.OUT/'video-memory-current.json').write_text(json.dumps(results,indent=2)+'\n')
        print('PASS: empty player has no playback allocations; repeated launch/exit:',json.dumps(results),flush=True)
    finally:q.close()

if __name__=='__main__':main()
