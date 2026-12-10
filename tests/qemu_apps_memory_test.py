#!/usr/bin/env python3
"""Private 1080p USB guest: idle app backing and repeated launch/close RAM."""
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
APPS=(('settings','Settings',0),('image_viewer','Image Viewer',0),
      ('screenshot','Screenshot',0),('notepad','Notepad',65536),
      ('archive_manager','Archive Manager',0),('explorer','File Explorer',2*1024*1024))
def main():
    source=smoke.ROOT/'wyzar-usb.img';smoke.OUT.mkdir(exist_ok=True)
    smoke.IMAGE=smoke.OUT/'apps-memory-test.img';smoke.BOOT_ISO=False
    with source.open('rb') as src,smoke.IMAGE.open('wb') as dst:copy_sparse(src,dst,source.stat().st_size)
    q=smoke.Qemu(resolution=(1920,1080))
    try:
        boot(q,'apps-memory-boot');time.sleep(2);p=AudioServiceProbe(q)
        def raw(address,size):
            path=smoke.OUT/'apps-memory-state.bin'
            assert not q.monitor(f'memsave 0x{address:x} {size} "{path}"')
            return path.read_bytes()
        def windows():
            q.command('stop')
            try:
                count=int.from_bytes(raw(p.symbols['g_window_count'],4),'little');result={}
                for pointer in struct.unpack('<'+'Q'*count,raw(p.symbols['g_window_list'],count*8)):
                    if pointer:
                        data=raw(pointer,344)
                        result[data[4:68].split(b'\0')[0].decode()]=struct.unpack_from('<4i',data,324)
                return result
            finally:q.command('cont')
        def wait(check,label):
            deadline=time.monotonic()+35
            while time.monotonic()<deadline:
                value=check()
                if value:return value
                time.sleep(.15)
            raise AssertionError(label+': '+q.capture('apps-memory-failure')[-1600:])
        def used():
            count=p.number('pmm_region_count',4);current=p.number('pmm_cur_region',4)
            regions=struct.unpack('<'+'Q'*2*count,p.read(p.symbols['pmm_regions'],count*16).to_bytes(count*16,'little'))
            free=p.number('pmm_free_count')*4096+sum(regions[i*2+1]-regions[i*2] for i in range(current,count))
            return p.number('total_usable_ram')-free
        def close(title):
            x,y,w,h=windows()[title];bar=p.number('g_title_h',4)
            target=(x+w-max(2,bar//10)-(bar+8)//2,y-bar//2)
            for _ in range(100):
                dx=target[0]-p.number('g_mouse_x',4);dy=target[1]-p.number('g_mouse_y',4)
                if not dx and not dy:break
                q.monitor(f'mouse_move {max(-90,min(90,dx))} {max(-90,min(90,dy))}');time.sleep(.05)
            else:raise AssertionError('Pointer did not reach '+title)
            time.sleep(.15);q.monitor('mouse_button 1');time.sleep(.08);q.monitor('mouse_button 0')
            wait(lambda:title not in windows(),title+' close');time.sleep(1)
        result={'boot_mib':round(used()/1048576,2),'cycles':[]};first_closed=0
        for cycle in range(2):
            values={}
            for name,title,limit in APPS:
                before=used();q.type('run /bin/'+name+'.wiz\n',pause=1)
                wait(lambda:title in windows(),title+' launch');time.sleep(.5)
                app=DoomProbe(p,'/bin/'+name+'.wiz',name+'.elf')
                heap='native_image_heap' if name in ('settings','image_viewer') else 'native_app_heap'
                committed=app.read(app.symbols[heap]+8,8)
                assert committed<=limit,(name,'idle heap',committed,limit)
                if name in ('settings','image_viewer'):
                    assert app.read(app.symbols['native_image_heap']+8,8)==0
                opened=used();assert opened-before<24*1048576,(name,'launch RAM',opened-before)
                close(title);closed=used()
                values[name]={'launch_delta_mib':round((opened-before)/1048576,2),
                              'closed_mib':round(closed/1048576,2),'heap_bytes':committed}
                print('PASS idle app:',cycle+1,name,json.dumps(values[name]),flush=True)
            result['cycles'].append(values)
            if not cycle:first_closed=used()
        assert used()-first_closed<4*1048576,('repeated launches accumulated memory',result)
        (smoke.OUT/'apps-memory-current.json').write_text(json.dumps(result,indent=2)+'\n')
        print('PASS: all idle apps avoid maximum workspaces; two launch/close cycles remain bounded',flush=True)
    finally:q.close()
if __name__=='__main__':main()
