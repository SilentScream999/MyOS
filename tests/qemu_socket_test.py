#!/usr/bin/env python3
"""Exercise native stream/datagram sockets against independent host sockets."""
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
    symbols={p[-1]:int(p[0],16) for line in subprocess.check_output(['nm','-n','-C','wyzar'],text=True).splitlines() if len(p:=line.split())>=3}
    source=(ROOT/'src/core/task.h').read_text();start=source.index('enum class TaskState');enum=source[start:source.index('};',start)+2]
    task='struct Task {'+source.split('struct Task {',1)[1].split('\n};',1)[0]+'\n};'
    task=task.replace('pid_t','uint32_t').replace('file*','void*');maxfds=re.search(r'#define MAX_FDS (\d+)',source)[1]
    helper=OUT/'socket-layout.cpp';binary=OUT/'socket-layout'
    helper.write_text('#include <cstdint>\n#include <cstddef>\n#include <cstdio>\n#define MAX_FDS '+maxfds+'\n'+enum+'\n'+task+
        '\nint main(){printf("%zu %zu %zu",offsetof(Task,cr3),offsetof(Task,next),offsetof(Task,executable));}\n')
    subprocess.run(['clang++','-std=c++20',str(helper),'-o',str(binary)],check=True)
    cr3_at,next_at,exec_at=map(int,subprocess.check_output([str(binary)]).split())
    server=socket.socket();server.bind(('127.0.0.1',0));server.listen();server.settimeout(90);tcp_port=server.getsockname()[1]
    udp=socket.socket(type=socket.SOCK_DGRAM);udp.bind(('127.0.0.1',0));udp.settimeout(90);udp_port=udp.getsockname()[1]
    forward=socket.socket();forward.bind(('127.0.0.1',0));forward_port=forward.getsockname()[1];forward.close()
    errors=[];workers=[];received=[]
    def handle(conn):
        try:
            with conn:
                conn.settimeout(40);body=bytearray()
                while chunk:=conn.recv(733):body.extend(chunk)
                index=body[0];assert len(body)==131117 and index<3,(index,len(body))
                expected=bytes((j+index)%251 for j in range(len(body)))
                if body!=expected:
                    mismatch=next(j for j in range(len(body)) if body[j]!=expected[j])
                    raise AssertionError(('stream mismatch',index,mismatch,body[mismatch:mismatch+24].hex(),expected[mismatch:mismatch+24].hex()))
                received.append(index);reply=bytes((j+index+17)%251 for j in range(len(body)))
                for offset in range(0,len(reply),997):conn.sendall(reply[offset:offset+997])
                conn.shutdown(socket.SHUT_WR)
        except Exception as error:errors.append(repr(error));print('TCP fixture:',repr(error),flush=True)
    def serve():
        try:
            for _ in range(3):
                conn,_=server.accept();worker=threading.Thread(target=handle,args=(conn,),daemon=True);workers.append(worker);worker.start()
        except Exception as error:errors.append(repr(error))
    def datagrams():
        try:
            for expected in (b'datagram',b''):
                data,peer=udp.recvfrom(2048);assert data==expected;udp.sendto(data,peer)
        except Exception as error:errors.append(repr(error))
    def passive():
        try:
            with socket.create_connection(('127.0.0.1',forward_port),timeout=20) as conn:
                conn.settimeout(30);body=bytes(j%241 for j in range(30007));conn.sendall(body);conn.shutdown(socket.SHUT_WR);echo=bytearray()
                while chunk:=conn.recv(613):echo.extend(chunk)
                assert echo==body,('passive echo',len(echo))
        except Exception as error:errors.append(repr(error))
    threads=[threading.Thread(target=f,daemon=True) for f in (serve,datagrams)]
    for thread in threads:thread.start()
    obj=OUT/'socket-probe.o';elf=OUT/'socket-probe.elf'
    subprocess.run(['clang','-O1','-g','-ffreestanding','-fno-stack-protector','-fno-pic','-fno-pie','-mno-red-zone','-target','x86_64-elf','-I.',f'-DTEST_TCP_PORT={tcp_port}',f'-DTEST_UDP_PORT={udp_port}','-c','tests/socket_probe.c','-o',str(obj)],check=True)
    subprocess.run(['ld.lld','-nostdlib','-Ttext=0x400000',str(obj),'-o',str(elf)],check=True)
    probe_symbols={p[-1]:int(p[0],16) for line in subprocess.check_output(['nm','-n',str(elf)],text=True).splitlines() if len(p:=line.split())>=3}
    with tempfile.TemporaryDirectory(prefix='socket-iso-',dir=OUT) as directory:
        stage=Path(directory);(stage/'boot').mkdir()
        for target,source in [('wyzar','wyzar'),('init.elf','build/init.elf')]: (stage/'boot'/target).write_bytes((ROOT/source).read_bytes())
        with tarfile.open(ROOT/'initrd.tar') as original,tarfile.open(stage/'boot/initrd.tar','w',format=tarfile.USTAR_FORMAT) as output:
            for item in original:output.addfile(item,original.extractfile(item) if item.isfile() else None)
            data=elf.read_bytes();item=tarfile.TarInfo('bin/socket_probe.elf');item.size=len(data);output.addfile(item,io.BytesIO(data))
        for target in ('limine.conf','limine-uefi-cd.bin'):(stage/target).write_bytes((ROOT/('limine/'+target if target.endswith('.bin') else target)).read_bytes())
        smoke.ISO_PATH=OUT/'socket-test.iso';smoke.BOOT_ISO=True
        subprocess.run(['xorriso','-as','mkisofs','--efi-boot','limine-uefi-cd.bin','-efi-boot-part','--efi-boot-image','--protective-msdos-label',str(stage),'-o',str(smoke.ISO_PATH)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    for present in (True,False):
        args=('-netdev',f'user,id=network,hostfwd=tcp:127.0.0.1:{forward_port}-:18082','-device','rtl8139,netdev=network,id=nic0',
              '-object',f'filter-dump,id=socketcap,netdev=network,file={OUT}/socket-test.pcap') if present else ('-nic','none')
        q=smoke.Qemu(storage=False,extra_args=args)
        def memory(address,size):
            path=OUT/'socket-memory.bin';q.command('stop')
            try:assert not q.monitor(f'memsave 0x{address:x} {size} "{path}"')
            finally:q.command('cont')
            return path.read_bytes()
        def number(address,size=8):return int.from_bytes(memory(address,size),'little')
        try:
            for _ in range(100):
                time.sleep(.5)
                try:log=q.capture('socket-boot' if present else 'socket-no-nic-boot')
                except AssertionError as error:
                    if 'Invalid addr' in str(error):continue
                    raise
                if '[wm] Shell task started inside WM frame.' in log:break
            else:raise AssertionError('Socket test boot failed')
            wait_shell(number,symbols);q.type('run /bin/socket_probe.elf\n',pause=.5)
            pointer=wait_task(number,memory,symbols,next_at,exec_at,'/bin/socket_probe.elf')
            cr3=number(pointer+cr3_at)&~4095
            def user_number(name,extra=0):
                address=probe_symbols[name]+extra;table=cr3
                for shift in (39,30,21,12):
                    entry=number(0xffff800000000000+table+((address>>shift)&511)*8);assert entry&1;table=entry&0x000ffffffffff000
                return number(0xffff800000000000+table+(address&4095),4)
            result=1;phase=0;passive_started=False
            for _ in range(500):
                result=user_number('socket_probe_result');phase=user_number('socket_probe_stage')
                if phase==3 and not passive_started:
                    thread=threading.Thread(target=passive,daemon=True);threads.append(thread);thread.start();passive_started=True
                if result!=1:break
                time.sleep(.1)
            assert result==(0x601d if present else 0x601e),('probe failed',result,phase,[user_number('socket_probe_progress',i*4) for i in range(6)],user_number('socket_probe_error'),errors)
            if present:assert number(symbols['ethernet::rx_overruns'],4)==0,'RX ring overflow under concurrent streams'
            q.capture('socket-complete' if present else 'socket-no-nic-complete')
            print('PASS: QEMU '+('native socket ABI/pointers, three concurrent 128 KiB TCP streams, backpressure, FIN/EOF, host-to-guest listen/accept/echo and UDP' if present else 'native sockets report unavailable without a NIC'),flush=True)
        finally:q.close()
    for thread in threads+workers:thread.join(2)
    server.close();udp.close();assert sorted(received)==[0,1,2] and not errors,(received,errors)

if __name__=='__main__':main()
