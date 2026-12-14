#!/usr/bin/env python3
"""Build with make all SMP_SELF_TEST=1, then run this in WSL.

Uses a disposable ISO under .storage-test; never attaches persistent storage.
Pass --disabled after building with SMP=0 SMP_SELF_TEST=1.
"""
import argparse
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import time
import qemu_storage_smoke as smoke

ROOT=Path(__file__).resolve().parents[1]

def package_iso():
    stage=smoke.OUT/'smp-iso-root'
    (stage/'boot').mkdir(parents=True,exist_ok=True)
    for name in ('wyzar','init.elf','initrd.tar'):
        shutil.copy2(ROOT/('build/'+name if name.endswith('.elf') else name),stage/'boot'/name)
    obj=smoke.OUT/'cpu-local-user.o';elf=smoke.OUT/'cpu-local-user.elf'
    subprocess.run(['clang','-target','x86_64-elf','-c',str(ROOT/'tests/cpu_local_user.S'),'-o',str(obj)],check=True)
    subprocess.run(['ld.lld','-nostdlib','-Ttext=0x400000','-o',str(elf),str(obj)],check=True)
    busy_obj=smoke.OUT/'smp-busy.o';busy_elf=smoke.OUT/'smp-busy.elf'
    subprocess.run(['clang','-target','x86_64-elf','-c',str(ROOT/'tests/smp_busy_user.S'),'-o',str(busy_obj)],check=True)
    subprocess.run(['ld.lld','-nostdlib','-Ttext=0x400000','-o',str(busy_elf),str(busy_obj)],check=True)
    info_obj=smoke.OUT/'cpu-info.o';info_elf=smoke.OUT/'cpu-info.elf'
    subprocess.run(['clang++','-std=c++20','-O1','-ffreestanding','-fno-builtin','-fno-stack-protector',
        '-fno-pic','-fno-pie','-mno-red-zone','-target','x86_64-elf','-I.',
        '-c',str(ROOT/'tests/cpu_info_probe.cpp'),'-o',str(info_obj)],check=True)
    subprocess.run(['ld.lld','-nostdlib','-Ttext=0x400000','-o',str(info_elf),str(info_obj)],check=True)
    # Append only to the disposable ISO's archive; preserve the real initrd.
    with tarfile.open(stage/'boot/initrd.tar','a',format=tarfile.USTAR_FORMAT) as archive:
        archive.add(elf,arcname='bin/cpu_local_test.elf')
        archive.add(busy_elf,arcname='bin/smp_busy.elf')
        archive.add(info_elf,arcname='bin/cpu_info.elf')
    shutil.copy2(ROOT/'limine.conf',stage/'limine.conf')
    shutil.copy2(ROOT/'limine/limine-uefi-cd.bin',stage/'limine-uefi-cd.bin')
    subprocess.run(['xorriso','-as','mkisofs','--efi-boot','limine-uefi-cd.bin',
                    '-efi-boot-part','--efi-boot-image','--protective-msdos-label',
                    str(stage),'-o',str(smoke.ISO_PATH)],check=True,
                   stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--disabled',action='store_true')
    parser.add_argument('--bsp-compositor',action='store_true',help='built with SMP_COMPOSITOR=0')
    parser.add_argument('--case',choices=['1','2','4','smt'])
    args=parser.parse_args()
    smoke.BOOT_ISO=True
    smoke.ISO_PATH=smoke.OUT/'smp.iso'
    package_iso()
    symbols=subprocess.check_output(['nm','-n','-C',str(ROOT/'wyzar')],text=True)
    def symbol(name):
        match=re.search(r'^([0-9a-f]+) . '+re.escape(name)+r'$',symbols,re.M)
        assert match,f'Missing {name}: build with SMP_SELF_TEST=1'
        return int(match[1],16)
    for case in (['4'] if args.disabled else ['1','2','4','smt']):
        if args.case and args.case!=case:continue
        count=4 if case=='smt' else int(case)
        topology='4,sockets=1,cores=2,threads=2' if case=='smt' else f'{count},sockets=1,cores={count},threads=1'
        # PS/2 input keeps this CPU test independent of USB enumeration timing
        # under heavily instrumented/optimized TCG boots.
        q=smoke.Qemu(storage=False,input_devices=False,extra_args=['-smp',topology,'-cpu','max'])
        def read(name,size):
            path=smoke.OUT/'smp-state.bin'
            address=name if isinstance(name,int) else symbol(name)
            assert not q.monitor(f'memsave 0x{address:x} {size} "{path}"')
            return int.from_bytes(path.read_bytes(),'little')
        try:
            log=''
            for _ in range(120):
                time.sleep(.5)
                try:log=q.capture(f'smp-{case}')
                except AssertionError:continue # firmware has not entered kernel yet
                assert 'KERNEL PANIC' not in log,log[-3000:]
                assert '[smp-test] Pixel' not in log,log[-3000:]
                if '[wm] Shell task started inside WM frame.' in log:break
            else:
                raise AssertionError(f'Boot timeout ({case}): {log[-5000:]}\n{q.monitor("info cpus")}\n{q.monitor("info registers")}')
            assert read('g_smp_render_test_passed',1)==1,log[-3000:]
            assert read('g_smp_foundation_test_passed',1)==1,log[-3000:]
            assert read('g_smp_tlb_test_passed',1)==1,log[-3000:]
            expected=1 if args.disabled else count
            assert read('g_smp_online_cpus',4)==expected,log[-3000:]
            worker=read('g_smp_worker_index',4)
            for _ in range(40):
                if expected==1 or args.bsp_compositor:break
                if read('g_smp_compositor_cpu',4) and read('g_smp_compositor_switches',8):break
                time.sleep(.05)
            migrated=expected>1 and not args.bsp_compositor
            assert read('g_smp_compositor_cpu',4)==(worker if migrated else 0)
            if migrated:
                assert read('g_smp_compositor_switches',8)>0
                wait_us=read('g_smp_gpu_wait_us',4)
                if wait_us:
                    for _ in range(80):
                        if read('g_smp_fine_wait_calls',8)>=8:break
                        time.sleep(.025)
                    assert read('g_smp_fine_wait_calls',8)>=8
                    assert read('g_smp_fine_wait_halts',8)>0
                    assert read('g_smp_fine_wait_elapsed',8)>=read('tsc_hz',8)*8*wait_us//1000000
            if expected>1:
                assert worker!=0xffffffff
                assert read('g_smp_compositor_jobs',8)>=48
                assert '[smp-test] AP compositor equivalence passed' in log
                assert '[smp-test] CPU-local isolation and concurrent AP/BSP allocation passed.' in log
                assert '[smp-test] Remote TLB remap/unmap acknowledgement passed with IF=0.' in log
                if case=='smt':assert read('g_smp_worker_separate_core',1)==1
                # Idle APs must halt rather than burn CPU polling mailboxes.
                for cpu in range(1,count):
                    q.monitor(f'cpu {cpu}')
                    for _ in range(40):
                        registers=q.monitor('info registers')
                        if 'HLT=1' in registers:break
                        time.sleep(.025) # a real compositor job may be in flight
                    else:raise AssertionError(f'AP {cpu} did not return to idle: {registers}')
                q.monitor('cpu 0')
            else:
                assert worker==0xffffffff
                assert read('g_smp_compositor_jobs',8)==0
            # Verify the desktop and userspace still receive scheduling/input.
            ticks=read('g_tick_count',8)
            pids=read('g_next_pid',4)
            q.type('run /bin/task_manager.wiz\n',pause=2)
            assert read('g_tick_count',8)>ticks
            log=q.capture(f'smp-{case}-desktop')
            assert 'KERNEL PANIC' not in log
            assert read('g_next_pid',4)>pids,log[-3000:]
            assert '[launcher] App launch failed' not in log
            child=read('g_next_pid',4)
            q.type('run /bin/cpu_info.elf\n',pause=0)
            for _ in range(100):
                if read('g_test_last_exit_pid',4)==child:break
                time.sleep(.1)
            else:raise AssertionError('Logical CPU/placement probe did not exit')
            assert read('g_test_last_exit_code',8)==0,'Logical CPU snapshots/placement/legacy syscall probe failed'
            topology=symbol('g_test_cpu_topology')
            assert read(topology,4)==expected
            assert read(topology+8,4)==1,'CPUID topology was not reported'
            assert read(topology+4,4)==(2 if case=='smt' and not args.disabled else expected)
            # Exercise user GS changes, DF preservation and unmapped user RSP.
            # The self-test build injects NMI-shaped entries on both GS windows.
            child=read('g_next_pid',4);nmis=read('g_cpu_test_nmis',8)
            q.type('run /bin/cpu_local_test.elf\n',pause=0)
            for _ in range(100):
                if read('g_test_last_exit_pid',4)==child:break
                log=q.capture(f'smp-{case}-user-entry')
                assert 'KERNEL PANIC' not in log,log[-3000:]
                time.sleep(.1)
            else:raise AssertionError(f'CPU-local user test did not exit ({case}): {log[-3000:]}')
            assert read('g_test_last_exit_code',8)==0
            assert read('g_cpu_test_nmis',8)-nmis>=8192
            assert read('g_bsp_cpu',8)==symbol('g_bsp_cpu')
            child=read('g_next_pid',4)
            usage=next(int(line.split()[0],16) for line in symbols.splitlines() if line.endswith('::usage'))
            q.type('run /bin/smp_busy.elf\n',pause=.2)
            assert read('g_next_pid',4)==child+1
            frames=read('g_compositor_frame',8);switches=read('g_smp_compositor_switches',8)
            ticks=read('g_tick_count',8)
            sampled=read(usage,8);frequency=read('tsc_hz',8)
            idle_before=read('g_idle_tsc_accum',8)
            for _ in range(80):
                q.monitor('mouse_move 4 2');time.sleep(.1)
                if read(usage,8)-sampled>=2*frequency and read(usage+16,4)>=80:break
            else:raise AssertionError('Desktop CPU HUD stopped sampling')
            hud=read(usage+16,4)
            assert hud>=80,('Unexpected Core 0 HUD',hud,'idle delta',read('g_idle_tsc_accum',8)-idle_before,
                            'elapsed',read(usage,8)-sampled,'last exit',read('g_test_last_exit_pid',4),
                            'busy PID',child,q.monitor('info registers'))
            assert read('g_tick_count',8)>ticks+100
            assert read('g_compositor_frame',8)>frames+5,'Compositor stalled behind CPU-bound userspace'
            if migrated:assert read('g_smp_compositor_switches',8)>switches
            q.monitor('sendkey ctrl-c')
            for _ in range(80):
                if read('g_test_last_exit_pid',4)==child:break
                time.sleep(.05)
            else:raise AssertionError('Busy process did not cancel')
            assert read('g_test_last_exit_code',8)==130
            print(f'QEMU {case}: {expected} CPUs online; logical CPU snapshots, process placement, TLB, entry, busy-app progress and cancellation passed.',flush=True)
        finally:q.close()

if __name__=='__main__':main()
