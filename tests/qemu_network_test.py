#!/usr/bin/env python3
"""Private diskless QEMU NIC/ABI/CLI checks against a local TCP fixture."""
import io
from pathlib import Path
import re
import socket
import subprocess
import tarfile
import tempfile
import threading
import time
import qemu_storage_smoke as smoke
from qemu_network_common import wait_shell,wait_task

ROOT,OUT=smoke.ROOT,smoke.OUT

def main():
    OUT.mkdir(exist_ok=True)
    symbols={line.split()[-1]:int(line.split()[0],16) for line in subprocess.check_output(['nm','-n','-C','wyzar'],text=True).splitlines() if len(line.split())>=3}
    # Extract the actual PCB and stack layout, without fixed kernel offsets.
    source=(ROOT/'src/core/task.h').read_text()
    start=source.index('enum class TaskState');enum=source[start:source.index('};',start)+2]
    task='struct Task {'+source.split('struct Task {',1)[1].split('\n};',1)[0]+'\n};'
    task=task.replace('pid_t','uint32_t').replace('file*','void*')
    maxfds=re.search(r'#define MAX_FDS (\d+)',source)[1]
    helper=OUT/'network-layout.cpp';binary=OUT/'network-layout'
    helper.write_text('#include <cstdint>\n#include <cstddef>\n#include <cstdio>\n#include "src/net/stack.h"\n#define MAX_FDS '+maxfds+'\n'+enum+'\n'+task+
        '\nint main(){printf("%zu %zu %zu %zu %zu",offsetof(Task,cr3),offsetof(Task,next),offsetof(Task,executable),offsetof(net::Stack,response),offsetof(net::Stack,error));}\n')
    subprocess.run(['clang++','-std=c++20','-I.',str(helper),'-o',str(binary)],check=True)
    cr3_at,next_at,exec_at,response_at,error_at=map(int,subprocess.check_output([str(binary)]).split())
    server=socket.socket();server.bind(('127.0.0.1',0));server.listen();port=server.getsockname()[1];server.settimeout(90)
    requests=[];errors=[]
    def serve():
        try:
            for _ in range(2):
                conn,_=server.accept()
                with conn:
                    conn.settimeout(10);data=conn.recv(4096);requests.append(data)
                    if data==b'hello network':time.sleep(.5)
                    conn.sendall(b'HTTP/1.0 200 OK\r\nContent-Length: 17\r\n\r\nWYZAR-NETWORK-OK\n' if data.startswith(b'GET ') else b'WYZAR-NETWORK-OK\n')
        except Exception as error:errors.append(str(error))
    thread=threading.Thread(target=serve,daemon=True);thread.start()
    obj=OUT/'network-probe.o';elf=OUT/'network-probe.elf'
    subprocess.run(['clang','-O1','-g','-ffreestanding','-fno-stack-protector','-fno-pic','-fno-pie','-mno-red-zone','-target','x86_64-elf','-I.',f'-DTEST_TCP_PORT={port}','-c','tests/network_probe.c','-o',str(obj)],check=True)
    subprocess.run(['ld.lld','-nostdlib','-Ttext=0x400000',str(obj),'-o',str(elf)],check=True)
    probe_symbols={line.split()[-1]:int(line.split()[0],16) for line in subprocess.check_output(['nm','-n',str(elf)],text=True).splitlines() if len(line.split())>=3}
    with tempfile.TemporaryDirectory(prefix='network-iso-',dir=OUT) as directory:
        stage=Path(directory);(stage/'boot').mkdir()
        for target,source in [('wyzar','wyzar'),('init.elf','build/init.elf')]:
            (stage/'boot'/target).write_bytes((ROOT/source).read_bytes())
        with tarfile.open(ROOT/'initrd.tar') as original,tarfile.open(stage/'boot/initrd.tar','w',format=tarfile.USTAR_FORMAT) as output:
            for item in original:output.addfile(item,original.extractfile(item) if item.isfile() else None)
            data=elf.read_bytes();item=tarfile.TarInfo('bin/network_probe.elf');item.size=len(data);output.addfile(item,io.BytesIO(data))
        for target in ('limine.conf','limine-uefi-cd.bin'):
            (stage/target).write_bytes((ROOT/('limine/'+target if target.endswith('.bin') else target)).read_bytes())
        smoke.ISO_PATH=OUT/'network-test.iso';smoke.BOOT_ISO=True
        subprocess.run(['xorriso','-as','mkisofs','--efi-boot','limine-uefi-cd.bin','-efi-boot-part','--efi-boot-image','--protective-msdos-label',str(stage),'-o',str(smoke.ISO_PATH)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    for adapter in ('rtl8139',None,'e1000'):
        present=adapter=='rtl8139'
        args=('-netdev','user,id=network','-device',f'{adapter},netdev=network,id=nic0') if adapter else ('-nic','none')
        q=smoke.Qemu(storage=False,extra_args=args)
        def memory(address,size):
            path=OUT/'network-memory.bin';q.command('stop')
            try:assert not q.monitor(f'memsave 0x{address:x} {size} "{path}"')
            finally:q.command('cont')
            return path.read_bytes()
        def number(address,size=8):return int.from_bytes(memory(address,size),'little')
        try:
            for _ in range(80):
                time.sleep(.5)
                try:log=q.capture('network-'+(adapter or 'no-nic')+'-boot')
                except AssertionError as error:
                    if 'Invalid addr' in str(error):continue
                    raise
                if '[wm] Shell task started inside WM frame.' in log:break
            else:raise AssertionError('Networking test boot failed')
            wait_shell(number,symbols)
            # The freestanding kernel does not run C++ dynamic initializers.
            assert number(symbols['rtl8168_driver::controller'])==symbols['rtl8168_driver::access']
            q.type('run /bin/network_probe.elf\n',pause=.5)
            pointer=wait_task(number,memory,symbols,next_at,exec_at,'/bin/network_probe.elf')
            cr3=number(pointer+cr3_at)&~4095
            def user_number(name):
                address=probe_symbols[name];table=cr3
                for shift in (39,30,21,12):
                    entry=number(0xffff800000000000+table+((address>>shift)&511)*8);assert entry&1
                    table=entry&0x000ffffffffff000
                return number(0xffff800000000000+table+(address&4095),4)
            result=1
            for _ in range(250):
                result=user_number('network_probe_result')
                if result!=1:break
                time.sleep(.1)
            assert result==(0x600d if present else 0x600e),('probe failed',present,result,errors)
            assert user_number('network_probe_device_count')==(1 if adapter else 0)
            assert user_number('network_probe_device_id')==({'rtl8139':0x813910ec,'e1000':0x100e8086}.get(adapter,0))
            q.monitor('sendkey ctrl-c 40');time.sleep(.6)
            q.type('net devices\n',pause=.5)
            q.type('net wifi runtime ',pause=.1)
            q.monitor('sendkey shift-c 40');time.sleep(.1)
            q.monitor('sendkey shift-a 40');time.sleep(.1)
            q.type('\n',pause=.5)
            q.type('net wifi scan ',pause=.1)
            q.monitor('sendkey shift-c 40');time.sleep(.1)
            q.monitor('sendkey shift-a 40');time.sleep(.1)
            q.type('\n',pause=.5)
            q.type('net wifi networks\n',pause=.5)
            q.type('net wifi survey ',pause=.1)
            q.monitor('sendkey shift-c 40');time.sleep(.1)
            q.monitor('sendkey shift-a 40');time.sleep(.1)
            q.type('\n',pause=.5)
            q.type('net wifi associate ',pause=.1)
            q.monitor('sendkey shift-c 40');time.sleep(.1)
            q.monitor('sendkey shift-a 40');time.sleep(.1)
            q.type('\n',pause=.5)
            q.type('net wifi choose 1\n',pause=.5)
            q.type('net wifi stop\n',pause=.5)
            q.type('net wifi\n',pause=.5)
            if present:
                q.type(f'net get 10.0.2.2 {port} /\n',pause=2)
                response=memory(symbols['ethernet::stack']+response_at,256)
                assert b'HTTP/1.0 200 OK' in response and b'WYZAR-NETWORK-OK' in response,response
                assert number(symbols['ethernet::stack']+error_at,4)==0
                q.command('set_link',{'name':'nic0','up':False});time.sleep(.5)
                assert not number(symbols['ethernet::link'],1)
                q.command('set_link',{'name':'nic0','up':True});time.sleep(.5)
                q.type('net ping 10.0.2.2\n',pause=1)
                assert number(symbols['ethernet::link'],1) and number(symbols['ethernet::stack']+error_at,4)==0
                q.capture('network-complete')
            print('PASS: QEMU '+('RTL8139 inventory/runtime ABI, interrupt notifications, asynchronous reset/profile restore/ping, 80 pings/TX reuse, TCP bytes/FIN, shell HTTP, invalid pointers/config, busy state, link recovery' if present else 'unsupported E1000 inventory with clean unavailable networking' if adapter else 'empty inventory, boot without NIC and clean unavailable responses'),flush=True)
        finally:q.close()
    server.close();assert not errors,errors
    assert requests[0]==b'hello network' and requests[1].startswith(b'GET / HTTP/1.0\r\n'),requests

if __name__=='__main__':main()
