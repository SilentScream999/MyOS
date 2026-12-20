#!/usr/bin/env python3
"""Real Settings, saved Ethernet profiles, cold boot and no-NIC recovery."""
import re
import struct
import subprocess
import time
from pathlib import Path
import qemu_storage_smoke as smoke
from qemu_network_common import wait_shell,wait_task
from run_explorer_tests import save_png
ROOT,OUT=smoke.ROOT,smoke.OUT

def main():
    OUT.mkdir(exist_ok=True);image=OUT/'network-settings.img';volume=OUT/'network-settings-root.img'
    assert image.resolve().parent==OUT.resolve() and not image.is_symlink()
    subprocess.run(['python3','tools/make_usb_image.py','--output',str(image),'--root-mib','192','--fresh'],check=True,stdout=subprocess.DEVNULL)
    obj=OUT/'network-settings-probe.o';elf=OUT/'network-settings-probe.elf'
    subprocess.run(['clang++','-std=c++20','-O1','-g','-ffreestanding','-fno-exceptions','-fno-rtti','-fno-stack-protector','-fno-pic','-fno-pie','-mno-red-zone','-target','x86_64-elf','-I.','-c','tests/network_settings_probe.cpp','-o',str(obj)],check=True)
    subprocess.run(['ld.lld','-nostdlib','-Ttext=0x400000',str(obj),'-o',str(elf)],check=True)
    with image.open('rb') as source:
        mbr=source.read(512);start,count=struct.unpack_from('<II',mbr,446+16+8);source.seek(start*512);volume.write_bytes(source.read(count*512))
    subprocess.run(['debugfs','-w','-R',f'write {elf} /bin/network_settings_probe.elf',str(volume)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
    with image.open('r+b') as target:target.seek(start*512);target.write(volume.read_bytes())
    symbols={p[-1]:int(p[0],16) for line in subprocess.check_output(['nm','-n','-C','wyzar'],text=True).splitlines() if len(p:=line.split())>=3}
    probe={p[-1]:int(p[0],16) for line in subprocess.check_output(['nm','-n',str(elf)],text=True).splitlines() if len(p:=line.split())>=3}
    source=(ROOT/'src/core/task.h').read_text();at=source.index('enum class TaskState');enum=source[at:source.index('};',at)+2]
    task='struct Task {'+source.split('struct Task {',1)[1].split('\n};',1)[0]+'\n};';task=task.replace('pid_t','uint32_t').replace('file*','void*')
    helper=OUT/'network-settings-layout.cpp';binary=OUT/'network-settings-layout';fds=re.search(r'#define MAX_FDS (\d+)',source)[1]
    helper.write_text('#include <cstdint>\n#include <cstddef>\n#include <cstdio>\n#define MAX_FDS '+fds+'\n'+enum+'\n'+task+
        '\nint main(){printf("%zu %zu %zu",offsetof(Task,cr3),offsetof(Task,next),offsetof(Task,executable));}\n')
    subprocess.run(['clang++','-std=c++20',str(helper),'-o',str(binary)],check=True);cr3_at,next_at,exec_at=map(int,subprocess.check_output([str(binary)]).split())
    smoke.IMAGE=image;smoke.BOOT_ISO=False
    for boot in (1,2,3):
        capture=OUT/f'network-settings-boot{boot}.pcap'
        args=('-netdev','user,id=network','-device','rtl8139,netdev=network,id=nic0','-object',f'filter-dump,id=capture,netdev=network,file={capture}') if boot<3 else ('-nic','none')
        q=smoke.Qemu(storage=True,resolution=(1280,800),extra_args=args)
        def memory(address,size):
            path=OUT/'network-settings-memory.bin';q.command('stop')
            try:assert not q.monitor(f'memsave 0x{address:x} {size} "{path}"');return path.read_bytes()
            finally:q.command('cont')
        def number(address,size=8):return int.from_bytes(memory(address,size),'little')
        def wait(check,label,seconds=35):
            deadline=time.monotonic()+seconds
            while time.monotonic()<deadline:
                if check():return
                time.sleep(.15)
            raise AssertionError(label+'\n'+q.capture('network-settings-failed')[-3000:])
        def windows():
            count=number(symbols['g_window_count'],4);pointers=memory(symbols['g_window_list'],count*8);result={}
            for (pointer,) in struct.iter_unpack('<Q',pointers):
                if pointer:
                    record=memory(pointer,384);result[record[4:68].split(b'\0')[0].decode(errors='replace')]=struct.unpack_from('<iiii',record,324)
            return result
        def key(code):q.monitor('sendkey '+code+' 60');time.sleep(.16)
        def click(local_x,local_y):
            x,y,_,_=windows()['Settings'];x+=local_x;y+=local_y
            for _ in range(80):
                dx=x-number(symbols['g_mouse_x'],4);dy=y-number(symbols['g_mouse_y'],4)
                if abs(dx)<=1 and abs(dy)<=1:break
                q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.015)
            else:raise AssertionError('Pointer did not reach Settings control')
            q.monitor('mouse_button 1');time.sleep(.08);q.monitor('mouse_button 0');time.sleep(.2)
        def screenshot(label):
            q.command('screendump',{'filename':str(OUT/(label+'.ppm'))});save_png(OUT/(label+'.ppm'),OUT/(label+'.png'))
        try:
            for _ in range(120):
                time.sleep(.5)
                try:log=q.capture(f'network-settings-boot{boot}')
                except AssertionError:continue
                if '[wm] Shell task started inside WM frame.' in log:break
            else:raise AssertionError('Network Settings boot failed')
            assert '[storage] WYZARDATA mounted as root /.' in log,log[-3500:]
            wait_shell(number,symbols);q.type('run /bin/network_settings_probe.elf\n',pause=.5)
            task_at=wait_task(number,memory,symbols,next_at,exec_at,'/bin/network_settings_probe.elf');cr3=number(task_at+cr3_at)&~4095
            def user_address(name):
                address=probe[name];table=cr3
                for shift in (39,30,21,12):
                    entry=number(0xffff800000000000+table+((address>>shift)&511)*8);assert entry&1;table=entry&0x000ffffffffff000
                return 0xffff800000000000+table+(address&4095)
            result_at=user_address('network_settings_result');stage_at=user_address('network_settings_stage')
            wait(lambda:number(stage_at,4)==boot*10+1 or number(result_at,4)!=1,'Probe setup',40)
            assert number(result_at,4)==1,('Probe setup failed',boot,number(result_at,4))
            wait(lambda:'Settings' in windows(),'Settings did not launch');key('ctrl-4');time.sleep(.4)
            _,_,w,h=windows()['Settings'];left=204;width=w-left-28;summary=136 if h>=620 else 96;card=158+summary
            screenshot(f'network-settings-{boot}-before')
            if boot==1:
                click(left+width-64,card+25) # Static; seed fields from the current lease.
                click(left+38,card+85);key('ctrl-a');q.type('10.0.2.44',pause=.1)
            elif boot==2:
                # No DHCP traffic may escape before the saved static profile is
                # restored and the user explicitly chooses automatic addressing.
                raw=capture.read_bytes();offset=24;dhcp=0
                while offset+16<=len(raw):
                    _,_,size,_=struct.unpack_from('<IIII',raw,offset);offset+=16;packet=raw[offset:offset+size];offset+=size
                    if len(packet)>=42 and packet[12:14]==b'\x08\x00' and packet[23]==17 and packet[36:38]==b'\x00C':dhcp+=1
                assert dhcp==0,('Saved static profile sent DHCP at boot',dhcp)
                click(left+width-183,card+25) # Automatic.
            click(left+width-74,card+196+29)
            wait(lambda:number(result_at,4)!=1,'Apply/save and verification',45)
            assert number(result_at,4)==0x6100+boot,('Profile probe failed',boot,number(result_at,4))
            if boot==1:
                click(left+194,117) # Diagnostics.
                click(left+74,card+140) # Ping the prefilled local gateway.
                def echo_reply():
                    raw=capture.read_bytes();offset=24
                    while offset+16<=len(raw):
                        _,_,size,_=struct.unpack_from('<IIII',raw,offset);offset+=16
                        packet=raw[offset:offset+size];offset+=size
                        if len(packet)>=42 and packet[12:14]==b'\x08\x00' and packet[23]==1 and packet[26:30]==b'\x0a\x00\x02\x02' and packet[34]==0:return True
                    return False
                wait(echo_reply,'Settings gateway ping did not receive an echo reply');time.sleep(.4);screenshot('network-settings-ping')
            time.sleep(.4);screenshot(f'network-settings-{boot}-applied');q.capture(f'network-settings-{boot}-complete')
            print('PASS: QEMU '+{1:'real Settings static apply, strict ABI, busy/save failure preservation and persisted profile',2:'cold-boot static restore without DHCP, real Settings DHCP apply and lease acquisition',3:'malformed-profile fallback, no-NIC Settings and saving a replacement boot profile'}[boot],flush=True)
        finally:q.close()

if __name__=='__main__':main()
