#!/usr/bin/env python3
"""Actual MSI/LAPIC delivery and NIC park/reconnect in a private test kernel."""
from pathlib import Path
import shlex
import subprocess
import tempfile
import time
import qemu_storage_smoke as smoke
ROOT,OUT=smoke.ROOT,smoke.OUT

def main():
    OUT.mkdir(exist_ok=True)
    dry=subprocess.check_output(['make','-n','-B','wyzar'],cwd=ROOT,text=True)
    compile=shlex.split(next(line for line in dry.splitlines() if line.startswith('clang++') and line.endswith('-o src/kernel.o')))
    obj=OUT/'network-irq-kernel.o';kernel=OUT/'network-irq-kernel'
    compile[compile.index('-o')+1]=str(obj);compile+=['-DNETWORK_IRQ_TEST=1']
    subprocess.run(compile,cwd=ROOT,check=True,stdout=subprocess.DEVNULL)
    link=shlex.split(next(line for line in dry.splitlines() if line.startswith('ld.lld') and '-o wyzar ' in line))
    link[link.index('-o')+1]=str(kernel);link[link.index('src/kernel.o')]=str(obj)
    subprocess.run(link,cwd=ROOT,check=True)
    symbols={line.split()[-1]:int(line.split()[0],16) for line in subprocess.check_output(['nm','-n','-C',str(kernel)],text=True).splitlines() if len(line.split())>=3}
    with tempfile.TemporaryDirectory(prefix='network-irq-iso-',dir=OUT) as directory:
        stage=Path(directory);(stage/'boot').mkdir()
        for source,target in [(kernel,'boot/wyzar'),(ROOT/'build/init.elf','boot/init.elf'),(ROOT/'initrd.tar','boot/initrd.tar'),
                              (ROOT/'limine.conf','limine.conf'),(ROOT/'limine/limine-uefi-cd.bin','limine-uefi-cd.bin')]:
            (stage/target).write_bytes(source.read_bytes())
        smoke.ISO_PATH=OUT/'network-irq-test.iso';smoke.BOOT_ISO=True
        subprocess.run(['xorriso','-as','mkisofs','--efi-boot','limine-uefi-cd.bin','-efi-boot-part','--efi-boot-image','--protective-msdos-label',str(stage),'-o',str(smoke.ISO_PATH)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    for cpus in (1,4):
        q=smoke.Qemu(storage=False,extra_args=('-smp',str(cpus),'-netdev','user,id=net','-device','rtl8139,netdev=net','-device','edu'))
        q.sock.settimeout(15)
        def number(name,size=4):
            path=OUT/'network-irq-memory.bin';address=symbols[name]
            # These aligned counters are read atomically; pausing a VM is not
            # needed to sample them and would perturb the interrupt wait test.
            response=q.monitor(f'memsave 0x{address:x} {size} "{path}"');assert not response,response
            return int.from_bytes(path.read_bytes(),'little')
        try:
            result=0
            for attempt in range(160):
                time.sleep(.5)
                try:result=number('network_irq_test_result')
                except AssertionError as error:
                    if 'Invalid addr' in str(error):continue
                    raise
                if result:break
            if result!=0x600d:
                path=OUT/'network-irq-failed.log'
                q.monitor(f'memsave 0x{symbols["g_klog_buffer"]:x} 65536 "{path}"')
                raise AssertionError(('MSI/park test failed',cpus,result,path.read_bytes().split(b'\0')[0].decode(errors='replace')[-2000:]))
            assert number('network_irq_test_count')==64 and number('network_irq_test_wakes')==64
            print(f'PASS: {cpus}-CPU QEMU actual PCI MSI/vector/LAPIC EOI, 64 blocked-worker wakeups, NIC sleep park/reconnect, preserved DMA and DHCP reacquisition',flush=True)
        finally:
            try:q.close()
            except (OSError,subprocess.TimeoutExpired):
                q.proc.terminate()
                try:q.proc.wait(timeout=5)
                except subprocess.TimeoutExpired:q.proc.kill();q.proc.wait(timeout=5)
    production=subprocess.check_output(['nm','-C','wyzar'],cwd=ROOT,text=True)
    assert 'network_irq_test_' not in production
    print('PASS: production kernel excludes the interrupt test backend',flush=True)

if __name__=='__main__':main()
