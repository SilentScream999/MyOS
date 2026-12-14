#!/usr/bin/env python3
"""Launch other apps during a deliberately slow Doom executable load.

Private USB copy only. The Doom ELF is padded to 31 MiB (still a valid ELF)
and USB bandwidth is capped at 2 MiB/s. Actual Start-menu and global shortcut
paths must paint Task Manager and a Terminal before Doom becomes runnable.
"""
import json
from pathlib import Path
import shutil
import struct
import subprocess
import time
import qemu_storage_smoke as smoke
from qemu_audio_test import boot
from audio_service_probe import AudioServiceProbe

def layout():
    helper=smoke.OUT/'doom-loading-layout.cpp';binary=helper.with_suffix('')
    helper.write_text('#include <cstdio>\n#include <cstddef>\n#include "src/gui/resources.h"\n#include "src/drivers/gpu_launch_trace.h"\n'
        'int main(){printf("%zu %zu %zu %zu %zu %zu %zu %zu %zu",'
        'sizeof(resources::Entry),offsetof(resources::Catalog,apps),offsetof(resources::App,exec),'
        'sizeof(GpuLaunchTrace),offsetof(GpuLaunchTrace,path),offsetof(GpuLaunchTrace,started),'
        'offsetof(GpuLaunchTrace,ready),offsetof(GpuLaunchTrace,created),offsetof(GpuLaunchTrace,painted));}\n')
    subprocess.run(['clang++','-std=c++20','-I.',str(helper),'-o',str(binary)],check=True)
    return list(map(int,subprocess.check_output([str(binary)]).split()))

def fixture():
    smoke.IMAGE=smoke.OUT/'doom-loading-concurrency.img';shutil.copyfile(smoke.ROOT/'wyzar-usb.img',smoke.IMAGE)
    padded=smoke.OUT/'doom-loading-padded.elf'
    with padded.open('wb') as f:
        f.write((smoke.ROOT/'build/doom.elf').read_bytes());f.truncate(31*1024*1024)
    package=smoke.OUT/'doom-loading-padded.wiz'
    subprocess.run(['python3','tools/wiz_pack.py','pack','--elf',str(padded),'--manifest','assets/apps/doom/app.manifest','-o',str(package)],check=True,stdout=subprocess.DEVNULL)
    with smoke.IMAGE.open('r+b') as image:
        mbr=image.read(512);start,count=struct.unpack_from('<II',mbr,446+16+8);image.seek(start*512)
        volume=smoke.OUT/'doom-loading-root.img'
        with volume.open('wb') as f:
            remaining=count*512
            while remaining:
                chunk=image.read(min(1048576,remaining));assert chunk;f.write(chunk);remaining-=len(chunk)
        commands=smoke.OUT/'doom-loading.debugfs'
        commands.write_text(f'rm /bin/doom.wiz\nwrite {package} /bin/doom.wiz\n')
        subprocess.run(['debugfs','-w','-f',str(commands),str(volume)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        subprocess.run(['e2fsck','-fn',str(volume)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        image.seek(start*512)
        with volume.open('rb') as f:shutil.copyfileobj(f,image)

def main():
    smoke.OUT.mkdir(exist_ok=True);entry_size,apps_at,exec_at,size,path_at,*offsets=layout();fixture()
    smoke.BOOT_ISO=True
    q=smoke.Qemu(extra_args=('-set','drive.stick.bps=2097152'))
    try:
        boot(q,'doom-loading-boot');p=AudioServiceProbe(q);hz=p.number('tsc_hz')
        def blob(address,n):return p.read(address,n).to_bytes(n,'little')
        def traces():
            data=blob(p.symbols['g_gpu_launches'],32*size);result={}
            for at in range(0,len(data),size):
                row=data[at:at+size];path=row[path_at:path_at+96].split(b'\0')[0].decode()
                if path:result[path]=[int.from_bytes(row[x:x+8],'little') for x in offsets]
            return result
        def move(x,y):
            for _ in range(100):
                dx=x-p.number('g_mouse_x',4);dy=y-p.number('g_mouse_y',4)
                if abs(dx)<=1 and abs(dy)<=1:return
                q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.02)
            raise AssertionError('Pointer target not reached')
        def click(x,y,pause=.25):
            move(x,y);q.monitor('mouse_button 1');time.sleep(.08);q.monitor('mouse_button 0');time.sleep(pause)
        catalog=p.number('g_resources_catalog');count=p.read(catalog,4)
        data=blob(p.read(catalog+apps_at,8),count*entry_size)
        paths=[data[i*entry_size+exec_at:i*entry_size+exec_at+256].split(b'\0')[0].decode() for i in range(count)]
        index=paths.index('/bin/doom.wiz')
        # Same scaled Start-menu geometry as wm_menu_geom, at the default 768 px.
        height=768;taskbar=p.number('g_taskbar_h',4)
        scale=lambda v,m:max(m,height*v//1080)
        header,row,pad,footer=scale(56,44)+scale(48,38),scale(38,26),scale(14,10),scale(64,52)
        menu_h=min(header+count*row+2*pad+footer,height*740//1080,height-taskbar-12)
        menu_y=height-taskbar-menu_h-height*4//1080
        assert header+pad+(index+1)*row<menu_h-footer,'Doom is outside visible menu rows'
        click(25,height-taskbar//2);assert p.number('g_menu_open',1)
        click(120,menu_y+header+pad+index*row+row//2,pause=.05)
        q.monitor('sendkey ctrl-shift-esc 120');time.sleep(.2)
        q.monitor('sendkey ctrl-alt-t 120')
        deadline=time.monotonic()+90
        while time.monotonic()<deadline:
            rows=traces()
            if all(path in rows and rows[path][-1] for path in ('/bin/doom.wiz','/bin/task_manager.wiz','/bin/init.elf')):break
            time.sleep(.25)
        else:raise AssertionError(('Missing first paint',rows))
        doom=rows['/bin/doom.wiz'];assert doom==sorted(doom),doom
        for path in ('/bin/task_manager.wiz','/bin/init.elf'):
            other=rows[path];assert other==sorted(other),other
            assert doom[0]<other[0]<other[-1]<doom[1],(path,other,doom)
        report={path:dict(zip(('started_ms','ready_ms','window_ms','paint_ms'),[round((x-doom[0])*1000/hz,2) for x in times])) for path,times in rows.items() if path in ('/bin/doom.wiz','/bin/task_manager.wiz','/bin/init.elf')}
        print(json.dumps(report,indent=2),flush=True)
        (smoke.OUT/'doom-loading-concurrency.json').write_text(json.dumps(report,indent=2))
        log=q.capture('doom-loading-complete')
        assert 'Kernel stack overflow' not in log and q.command('query-status')['running']
        print('PASS: real Start launch + Task Manager and Terminal paint before a throttled Doom ELF finishes loading',flush=True)
    except Exception:
        q.capture('doom-loading-failed');raise
    finally:q.close()

if __name__=='__main__':main()
