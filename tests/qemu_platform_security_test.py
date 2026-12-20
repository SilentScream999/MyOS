#!/usr/bin/env python3
"""UTC confirmation/persistence and hardware RNG syscall tests; artifacts stay local."""
import io
from pathlib import Path
import re
import struct
import subprocess
import tarfile
import tempfile
import time
import qemu_storage_smoke as smoke
from qemu_network_common import wait_shell,wait_task

ROOT,OUT=smoke.ROOT,smoke.OUT

def main():
    OUT.mkdir(exist_ok=True)
    image=OUT/'platform-security.img';volume=OUT/'platform-security-root.img'
    assert image.resolve().parent==OUT.resolve() and not image.is_symlink()
    subprocess.run(['python3','tools/make_usb_image.py','--output',str(image),'--root-mib','192','--fresh'],check=True,stdout=subprocess.DEVNULL)
    obj=OUT/'platform-security-probe.o';elf=OUT/'platform-security-probe.elf'
    subprocess.run(['clang++','-std=c++20','-O1','-g','-ffreestanding','-fno-exceptions','-fno-rtti','-fno-stack-protector','-fno-pic','-fno-pie','-mno-red-zone','-target','x86_64-elf','-I.','-c','tests/platform_security_probe.cpp','-o',str(obj)],check=True)
    subprocess.run(['ld.lld','-nostdlib','-Ttext=0x400000',str(obj),'-o',str(elf)],check=True)
    manifest=OUT/'platform-security.manifest';package=OUT/'platform-probe.wiz'
    manifest.write_text('id=platform-probe\nname=Platform probe\nversion=1.0\nabi=31\ntype=gui\n')
    subprocess.run(['python3','tools/wiz_pack.py','pack','--elf',str(elf),'--manifest',str(manifest),'-o',str(package)],check=True,stdout=subprocess.DEVNULL)
    with image.open('rb') as source:
        mbr=source.read(512);start,count=struct.unpack_from('<II',mbr,446+16+8);source.seek(start*512);volume.write_bytes(source.read(count*512))
    subprocess.run(['debugfs','-w','-R',f'write {package} /bin/platform-probe.wiz',str(volume)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
    with image.open('r+b') as target:target.seek(start*512);target.write(volume.read_bytes())
    symbols={p[-1]:int(p[0],16) for line in subprocess.check_output(['nm','-n','-C','wyzar'],text=True).splitlines() if len(p:=line.split())>=3}
    probe={p[-1]:int(p[0],16) for line in subprocess.check_output(['nm','-n',str(elf)],text=True).splitlines() if len(p:=line.split())>=3}
    source=(ROOT/'src/core/task.h').read_text();at=source.index('enum class TaskState');enum=source[at:source.index('};',at)+2]
    task='struct Task {'+source.split('struct Task {',1)[1].split('\n};',1)[0]+'\n};';task=task.replace('pid_t','uint32_t').replace('file*','void*')
    helper=OUT/'platform-security-layout.cpp';binary=OUT/'platform-security-layout';fds=re.search(r'#define MAX_FDS (\d+)',source)[1]
    helper.write_text('#include <cstdint>\n#include <cstddef>\n#include <cstdio>\n#define MAX_FDS '+fds+'\n'+enum+'\n'+task+
        '\nint main(){printf("%zu %zu %zu",offsetof(Task,cr3),offsetof(Task,next),offsetof(Task,executable));}\n')
    subprocess.run(['clang++','-std=c++20',str(helper),'-o',str(binary)],check=True);cr3_at,next_at,exec_at=map(int,subprocess.check_output([str(binary)]).split())
    with tempfile.TemporaryDirectory(prefix='platform-iso-',dir=OUT) as directory:
        stage=Path(directory);(stage/'boot').mkdir()
        for target,source in [('wyzar','wyzar'),('init.elf','build/init.elf')]:
            (stage/'boot'/target).write_bytes((ROOT/source).read_bytes())
        with tarfile.open(ROOT/'initrd.tar') as original,tarfile.open(stage/'boot/initrd.tar','w',format=tarfile.USTAR_FORMAT) as output:
            for item in original:output.addfile(item,original.extractfile(item) if item.isfile() else None)
            data=package.read_bytes();item=tarfile.TarInfo('bin/platform-probe.wiz');item.size=len(data);output.addfile(item,io.BytesIO(data))
        for target in ('limine.conf','limine-uefi-cd.bin'):
            (stage/target).write_bytes((ROOT/('limine/'+target if target.endswith('.bin') else target)).read_bytes())
        smoke.ISO_PATH=OUT/'platform-security.iso'
        subprocess.run(['xorriso','-as','mkisofs','--efi-boot','limine-uefi-cd.bin','-efi-boot-part','--efi-boot-image','--protective-msdos-label',str(stage),'-o',str(smoke.ISO_PATH)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    smoke.IMAGE=image
    for boot in (1,2,3,4):
        smoke.BOOT_ISO=boot==4
        cpu='max,-rdrand,-rdseed' if boot==2 else 'max'
        q=smoke.Qemu(storage=boot!=4,extra_args=('-nic','none','-cpu',cpu,'-smp','4','-rtc','base=2026-12-14T18:00:00'))
        q.sock.settimeout(20)
        def memory(address,size):
            path=OUT/'platform-security-memory.bin';q.command('stop')
            try:assert not q.monitor(f'memsave 0x{address:x} {size} "{path}"');return path.read_bytes()
            finally:q.command('cont')
        def number(address,size=8):return int.from_bytes(memory(address,size),'little')
        def wait(check,label,seconds=45):
            deadline=time.monotonic()+seconds
            while time.monotonic()<deadline:
                if check():return
                time.sleep(.15)
            raise AssertionError(label+'\n'+q.capture('platform-security-failed')[-3000:])
        try:
            for _ in range(140):
                time.sleep(.5)
                try:log=q.capture(f'platform-security-boot{boot}')
                except AssertionError:continue
                if '[wm] Shell task started inside WM frame.' in log:break
            else:raise AssertionError('Platform security boot failed')
            if boot!=4:assert '[storage] WYZARDATA mounted as root /.' in log,log[-3500:]
            wait_shell(number,symbols);q.type('run /bin/platform-probe.wiz\n',pause=.5)
            task_at=wait_task(number,memory,symbols,next_at,exec_at,'/bin/platform-probe.wiz');cr3=number(task_at+cr3_at)&~4095
            def user_address(name):
                address=probe[name];table=cr3
                for shift in (39,30,21,12):
                    entry=number(0xffff800000000000+table+((address>>shift)&511)*8);assert entry&1;table=entry&0x000ffffffffff000
                return 0xffff800000000000+table+(address&4095)
            result_at=user_address('platform_security_result');stage_at=user_address('platform_security_stage')
            if boot!=4:
                wait(lambda:number(stage_at,4)==boot*10+1 or number(result_at,4)!=1,'Probe setup')
                assert number(result_at,4)==1,('Probe setup failed',boot,number(result_at,4))
                # The probe runs without taking terminal input. Exercise the
                # actual shell built-in while the probe observes its API result.
                q.type('time '+{1:'rtc 420',2:'clear',3:'rtc 0'}[boot]+'\n',pause=.5)
            wait(lambda:number(result_at,4)!=1,'Clock save/entropy checks')
            assert number(result_at,4)==0x7100+boot,('Probe failed',boot,number(result_at,4))
            q.capture(f'platform-security-{boot}-complete')
            print('PASS: QEMU '+{1:'strict clock/RNG ABI, unmapped-page atomic rejection, hardware entropy, failed-save preservation and shell UTC confirmation',2:'cold-boot UTC restore, missing hardware entropy fails closed and shell confirmation clearing',3:'malformed time-profile fallback and shell UTC re-confirmation',4:'diskless recovery time confirmation and session-only persistence'}[boot],flush=True)
        finally:
            try:q.close()
            except (TimeoutError,subprocess.TimeoutExpired):q.proc.kill();q.proc.wait(timeout=5)

if __name__=='__main__':main()
