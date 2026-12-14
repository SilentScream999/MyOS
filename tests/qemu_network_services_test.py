#!/usr/bin/env python3
"""UDP/DHCP/DNS against a hermetic Ethernet peer through the actual NIC."""
import io
from pathlib import Path
import re
import subprocess
import tarfile
import tempfile
import time
import qemu_storage_smoke as smoke
from network_peer import Peer

ROOT,OUT=smoke.ROOT,smoke.OUT

def main():
    OUT.mkdir(exist_ok=True)
    symbols={line.split()[-1]:int(line.split()[0],16) for line in subprocess.check_output(['nm','-n','-C','wyzar'],text=True).splitlines() if len(line.split())>=3}
    source=(ROOT/'src/core/task.h').read_text();start=source.index('enum class TaskState');enum=source[start:source.index('};',start)+2]
    task='struct Task {'+source.split('struct Task {',1)[1].split('\n};',1)[0]+'\n};';task=task.replace('pid_t','uint32_t').replace('file*','void*')
    maxfds=re.search(r'#define MAX_FDS (\d+)',source)[1]
    helper=OUT/'network-services-layout.cpp';binary=OUT/'network-services-layout'
    helper.write_text('#include <cstdint>\n#include <cstddef>\n#include <cstdio>\n#include "src/net/services.h"\n#define MAX_FDS '+maxfds+'\n'+enum+'\n'+task+
        '\nint main(){printf("%zu %zu %zu %zu %zu",offsetof(Task,cr3),offsetof(Task,next),offsetof(Task,executable),offsetof(net::Stack,response),offsetof(net::Stack,address));}\n')
    subprocess.run(['clang++','-std=c++20','-I.',str(helper),'-o',str(binary)],check=True)
    cr3_at,next_at,exec_at,response_at,address_at=map(int,subprocess.check_output([str(binary)]).split())
    obj=OUT/'network-services-probe.o';elf=OUT/'network-services-probe.elf'
    subprocess.run(['clang','-O1','-g','-ffreestanding','-fno-stack-protector','-fno-pic','-fno-pie','-mno-red-zone','-target','x86_64-elf','-I.','-c','tests/network_services_probe.c','-o',str(obj)],check=True)
    subprocess.run(['ld.lld','-nostdlib','-Ttext=0x400000',str(obj),'-o',str(elf)],check=True)
    user_symbols={line.split()[-1]:int(line.split()[0],16) for line in subprocess.check_output(['nm','-n',str(elf)],text=True).splitlines() if len(line.split())>=3}
    with tempfile.TemporaryDirectory(prefix='network-services-iso-',dir=OUT) as directory:
        stage=Path(directory);(stage/'boot').mkdir()
        for target,origin in [('wyzar','wyzar'),('init.elf','build/init.elf')]:
            (stage/'boot'/target).write_bytes((ROOT/origin).read_bytes())
        with tarfile.open(ROOT/'initrd.tar') as original,tarfile.open(stage/'boot/initrd.tar','w',format=tarfile.USTAR_FORMAT) as output:
            for item in original:output.addfile(item,original.extractfile(item) if item.isfile() else None)
            data=elf.read_bytes();item=tarfile.TarInfo('bin/network_services_probe.elf');item.size=len(data);output.addfile(item,io.BytesIO(data))
        (stage/'limine.conf').write_bytes((ROOT/'limine.conf').read_bytes());(stage/'limine-uefi-cd.bin').write_bytes((ROOT/'limine/limine-uefi-cd.bin').read_bytes())
        smoke.BOOT_ISO=True;smoke.ISO_PATH=OUT/'network-services-test.iso'
        subprocess.run(['xorriso','-as','mkisofs','--efi-boot','limine-uefi-cd.bin','-efi-boot-part','--efi-boot-image','--protective-msdos-label',str(stage),'-o',str(smoke.ISO_PATH)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    peer=Peer();q=None
    try:
        q=smoke.Qemu(storage=False,extra_args=('-netdev',f'socket,id=network,connect=127.0.0.1:{peer.port}','-device','rtl8139,netdev=network,id=nic0'))
        def memory(address,size):
            path=OUT/'network-services-memory.bin';q.command('stop')
            try:assert not q.monitor(f'memsave 0x{address:x} {size} "{path}"')
            finally:q.command('cont')
            return path.read_bytes()
        def number(address,size=8):return int.from_bytes(memory(address,size),'little')
        for _ in range(80):
            time.sleep(.5)
            try:log=q.capture('network-services-boot')
            except AssertionError as error:
                if 'Invalid addr' in str(error):continue
                raise
            if '[init] Decoupled terminal boot.' in log:break
        else:raise AssertionError('Network services test did not boot')
        q.type('run /bin/network_services_probe.elf\n',pause=.5)
        head=number(symbols['g_task_list']);pointer=head
        for _ in range(100):
            if memory(pointer+exec_at,256).split(b'\0')[0]==b'/bin/network_services_probe.elf':break
            pointer=number(pointer+next_at);assert pointer!=head,'Services probe did not launch'
        cr3=number(pointer+cr3_at)&~4095
        def physical(name):
            address=user_symbols[name];table=cr3
            for shift in (39,30,21,12):
                entry=number(0xffff800000000000+table+((address>>shift)&511)*8);assert entry&1;table=entry&0x000ffffffffff000
            return 0xffff800000000000+table+(address&4095)
        result_at=physical('network_services_result');stage_at=physical('network_services_stage');result=1
        for _ in range(600):
            result=number(result_at,4)
            if result!=1 or peer.errors:break
            time.sleep(.1)
        assert not peer.errors,peer.errors
        assert result==0x601d,('services probe failed',result,number(stage_at,4),dict(peer.counts),dict(peer.names))
        assert peer.counts['discover']>=2 and peer.counts['renew_ack']==1 and peer.counts['rebind_ack']==1,dict(peer.counts)
        q.monitor('sendkey ctrl-c 40');time.sleep(.6)
        q.type('net resolve host.test\n',pause=.6)
        assert memory(symbols['ethernet::stack']+response_at,4)==b'\x0a\x2a\0\x01'
        q.command('set_link',{'name':'nic0','up':False});time.sleep(.4)
        assert number(symbols['ethernet::stack']+address_at,4)==0,'Link loss retained DHCP configuration'
        q.command('set_link',{'name':'nic0','up':True})
        for _ in range(100):
            if number(symbols['ethernet::stack']+address_at,4):break
            time.sleep(.1)
        else:raise AssertionError(('DHCP did not reacquire after link recovery',peer.errors,dict(peer.counts)))
        q.type('net ping host.test\n',pause=.8);q.type('net status\n',pause=.4)
        q.capture('network-services-complete')
        assert peer.counts['ping']>=1 and peer.names['host.test']>=3 and peer.names['alias.test']>=1
        print('PASS: QEMU UDP payload/empty/queue bounds/handles, automatic DHCP, DNS A/CNAME/NXDOMAIN/truncation/cache/TTL, renewal/rebinding/expiry/reacquisition and link recovery',flush=True)
        print('Fixture packets:',dict(peer.counts),'DNS:',dict(peer.names),flush=True)
    finally:
        if q:q.close()
        peer.close()

if __name__=='__main__':main()
