#!/usr/bin/env python3
"""Private native Wi-Fi crypto probe; no radio, network or credentials used."""
import io
from pathlib import Path
import re
import subprocess
import tarfile
import tempfile
import time
import qemu_storage_smoke as smoke
from qemu_network_common import wait_shell,wait_task
ROOT,OUT=smoke.ROOT,smoke.OUT
def main():
    elf=ROOT/'build/wifi-security-probe.elf';assert elf.exists()
    def symbols(path):return {p[-1]:int(p[0],16) for line in subprocess.check_output(['nm','-n','-C',str(path)],text=True).splitlines() if len(p:=line.split())>=3}
    kernel=symbols(ROOT/'wyzar');probe=symbols(elf)
    source=(ROOT/'src/core/task.h').read_text();at=source.index('enum class TaskState');enum=source[at:source.index('};',at)+2]
    task='struct Task {'+source.split('struct Task {',1)[1].split('\n};',1)[0]+'\n};'
    task=task.replace('pid_t','uint32_t').replace('file*','void*');fds=re.search(r'#define MAX_FDS (\d+)',source)[1]
    helper=OUT/'wifi-security-layout.cpp';binary=OUT/'wifi-security-layout'
    helper.write_text('#include <cstdint>\n#include <cstddef>\n#include <cstdio>\n#define MAX_FDS '+fds+'\n'+enum+'\n'+task+
        '\nint main(){printf("%zu %zu %zu",offsetof(Task,cr3),offsetof(Task,next),offsetof(Task,executable));}\n')
    subprocess.run(['clang++','-std=c++20',str(helper),'-o',str(binary)],check=True)
    cr3_at,next_at,exec_at=map(int,subprocess.check_output([str(binary)]).split())
    with tempfile.TemporaryDirectory(prefix='wifi-security-',dir=OUT) as directory:
        stage=Path(directory);(stage/'boot').mkdir()
        for target,original in [('wyzar','wyzar'),('init.elf','build/init.elf')]:
            (stage/'boot'/target).write_bytes((ROOT/original).read_bytes())
        with tarfile.open(ROOT/'initrd.tar') as original,tarfile.open(stage/'boot/initrd.tar','w',format=tarfile.USTAR_FORMAT) as output:
            for item in original:output.addfile(item,original.extractfile(item) if item.isfile() else None)
            for target,path in [('bin/wifi_security_probe.elf',elf),('share/wifi-protocol-notices.txt',ROOT/'user/wifi/PROTOCOL-NOTICES.txt')]:
                data=path.read_bytes();item=tarfile.TarInfo(target);item.size=len(data);output.addfile(item,io.BytesIO(data))
        for target in ('limine.conf','limine-uefi-cd.bin'):
            (stage/target).write_bytes((ROOT/('limine/'+target if target.endswith('.bin') else target)).read_bytes())
        smoke.ISO_PATH=OUT/'wifi-security.iso';smoke.BOOT_ISO=True
        subprocess.run(['xorriso','-as','mkisofs','--efi-boot','limine-uefi-cd.bin','-efi-boot-part','--efi-boot-image','--protective-msdos-label',str(stage),'-o',str(smoke.ISO_PATH)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    for cpu,expected in [('max',0x600d),('max,-rdrand,-rdseed',2)]:
        q=smoke.Qemu(storage=False,extra_args=('-nic','none','-cpu',cpu));q.sock.settimeout(20)
        def memory(address,size):
            path=OUT/'wifi-security-memory.bin';q.command('stop')
            try:assert not q.monitor(f'memsave 0x{address:x} {size} "{path}"');return path.read_bytes()
            finally:q.command('cont')
        def number(address,size=8):return int.from_bytes(memory(address,size),'little')
        try:
            for _ in range(100):
                time.sleep(.5)
                try:log=q.capture('wifi-security-boot')
                except AssertionError:continue
                if '[wm] Shell task started inside WM frame.' in log:break
            else:raise AssertionError('Wi-Fi crypto probe boot failed')
            wait_shell(number,kernel);q.type('run /bin/wifi_security_probe.elf\n',pause=.5)
            task_at=wait_task(number,memory,kernel,next_at,exec_at,'/bin/wifi_security_probe.elf');cr3=number(task_at+cr3_at)&~4095
            address=probe['wifi_security_probe_result'];table=cr3
            for shift in (39,30,21,12):
                entry=number(0xffff800000000000+table+((address>>shift)&511)*8);assert entry&1;table=entry&0x000ffffffffff000
            result_at=0xffff800000000000+table+(address&4095)
            for _ in range(200):
                result=number(result_at,4)
                if result!=1:break
                time.sleep(.1)
            assert result==expected,('native Wi-Fi crypto probe failed',cpu,result)
            print('PASS: native WPA2 PMK/CCMP, private heap and secure RNG syscalls' if expected==0x600d else 'PASS: native Wi-Fi crypto refuses missing hardware entropy',flush=True)
        finally:q.close()
if __name__=='__main__':main()
