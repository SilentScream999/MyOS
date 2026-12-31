#!/usr/bin/env python3
"""Real uACPI AML evaluation and tray behavior in a disposable RAM-only guest.

Requires iasl (IASL may point at a locally extracted acpica-tools binary).
Run after make iso. No physical EC, persistent disks or laptop timing claims.
"""
import os
import socket
import struct
import subprocess
import time
import qemu_storage_smoke as smoke
from qemu_audio_test import boot


def main():
    smoke.OUT.mkdir(exist_ok=True)
    smoke.BOOT_ISO=True
    symbols=subprocess.check_output(['nm','-n','-C',str(smoke.ROOT/'wyzar')],text=True).splitlines()
    def address(name):
        return next(int(line.split()[0],16) for line in symbols if line.split()[-1]==name)
    sample_address=address('battery::value')
    popup_address=address('g_taskbar_popup')
    memory=smoke.OUT/'battery-memory.bin'
    def read(q,addr,count):
        assert not q.monitor(f'memsave 0x{addr:x} {count} "{memory}"')
        return memory.read_bytes()
    # Read the genuine C++ layout instead of hardcoding bool/padding offsets.
    helper=smoke.OUT/'battery-layout.cpp';binary=smoke.OUT/'battery-layout'
    fields=('detected','present','percent','minutes','ac_known','ac','status_known','charging','discharging','critical')
    helper.write_text('#include <cstdio>\n#include <cstddef>\n#include "src/drivers/battery.h"\nint main(){'
        + ''.join(f'printf("%zu ",offsetof(battery::Snapshot,{field}));' for field in fields)+'}')
    subprocess.run(['clang++','-I'+str(smoke.ROOT),str(helper),'-o',str(binary)],check=True)
    offsets=dict(zip(fields,map(int,subprocess.check_output([str(binary)]).split())))
    def snapshot(q):
        q.command('stop')
        try:
            data=read(q,sample_address,40)
            return {name:int.from_bytes(data[offset:offset+(4 if name in fields[:4] else 1)],'little',signed=name in ('percent','minutes')) for name,offset in offsets.items()}
        finally:q.command('cont')
    def wait(q,check,label):
        deadline=time.monotonic()+18
        while time.monotonic()<deadline:
            s=snapshot(q)
            if check(s):return s
            time.sleep(.3)
        raise AssertionError((label,s,q.capture('battery-failure')[-5000:]))

    q=smoke.Qemu(storage=False,resolution=(1280,800))
    try:
        boot(q,'battery-desktop')
        assert snapshot(q)['detected']==0
        assert 'Battery: ACPI system-battery slots detected:' in q.capture('battery-desktop')
        print('PASS: desktop ACPI initialized, no battery detected, shell responsive',flush=True)
    finally:q.close()

    prefix=smoke.OUT/'battery-fixture'
    subprocess.run([os.environ.get('IASL','iasl'),'-p',str(prefix),str(smoke.ROOT/'tests/fixtures/battery.asl')],check=True)
    q=smoke.Qemu(storage=False,resolution=(1280,800),extra_args=(
        '-acpitable',f'file={prefix}.aml','-qtest','tcp:127.0.0.1:45457,server=on,wait=off'))
    channel=None
    try:
        boot(q,'battery-laptop')
        hhdm=int.from_bytes(read(q,address('HHDM'),8),'little')
        assert int.from_bytes(read(q,hhdm+0x80020,4),'little')==3, 'Native AML arguments are not writable'
        channel=socket.create_connection(('127.0.0.1',45457),timeout=3).makefile('rwb')
        def mailbox(ac,present,state,rate,remaining,full=50000,fail=0,bix_fail=0):
            payload=struct.pack('<8I',ac,present,state,rate,remaining,full,fail,bix_fail)
            channel.write(f'write 0x80000 {len(payload)} 0x{payload.hex()}\n'.encode());channel.flush()
            assert channel.readline().strip()==b'OK'
        mailbox(0,1,1,10000,25000,bix_fail=1)
        wait(q,lambda s:s['percent']==50 and s['discharging'] and s['ac_known'] and not s['ac'],'50% discharging')
        info_count=int.from_bytes(read(q,address('battery_acpi::info_reads'),8),'little')
        deadline=time.monotonic()+12
        while True:
            report=read(q,address('battery_acpi::report_text'),8192).split(b'\0')[0]
            sample_values=dict(line.split(b'=',1) for line in report.splitlines() if b'=' in line)
            if (int(sample_values.get(b'last_update_tick_ms',b'0'))>0 and
                    b'last_update_other_cpu_us' in sample_values and
                    b'present_voltage_mv' in sample_values):
                break
            assert time.monotonic()<deadline, 'Completed battery update timing was not published'
            time.sleep(.2)
        assert b'percent=50\n' in report and b'battery_slots=1\n' in report
        assert int(sample_values[b'aml_runtime_alloc_hits_total'])>0, 'Runtime AML did not use the allocation cache'
        assert int(sample_values[b'report_publish_failures_total'])==0
        phase_names=(b'ac_before',b'presence',b'information',b'status',b'ac_after')
        phase_cpu=sum(int(sample_values[b'sample_'+name+b'_cpu_us']) for name in phase_names)
        assert phase_cpu<=int(sample_values[b'sample_cpu_us']), 'Battery phase CPU timings overlap'
        for prefix in (b'last_update_',b'peak_update_'):
            total=int(sample_values[prefix+b'cpu_us'])
            parts=sum(int(sample_values[prefix+name+b'_cpu_us']) for name in
                      (b'events',b'read',b'report',b'publish',b'ui',b'tail',b'other'))
            assert total==parts, 'Whole-worker update timings omit or overlap CPU work'
            assert int(sample_values[prefix+b'tick_ms'])<int(sample_values[b'sample_tick_ms'])
        assert int(sample_values[b'peak_update_cpu_us'])>=int(sample_values[b'last_update_cpu_us'])
        mailbox(0,1,1,10000,20000,bix_fail=1)
        wait(q,lambda s:s['percent']==40,'_BIF fallback')
        mailbox(0,1,1,10000,25000)
        wait(q,lambda s:s['percent']==50 and s['minutes']==150,'Stable time estimate')
        assert int.from_bytes(read(q,address('battery_acpi::info_reads'),8),'little')==info_count,'Static information was reread during live status polling'
        # Click the actual battery tray slot and exercise the opaque popup.
        bar=int.from_bytes(read(q,address('g_taskbar_h'),4),'little')
        mouse=next(m for m in q.command('query-mice') if 'USB' in m['name'] or 'HID' in m['name'])
        q.monitor(f"mouse_set {mouse['index']}")
        def click(x,y):
            for _ in range(80):
                mx=int.from_bytes(read(q,address('g_mouse_x'),4),'little');my=int.from_bytes(read(q,address('g_mouse_y'),4),'little')
                dx=x-mx;dy=y-my
                if abs(dx)<=1 and abs(dy)<=1:break
                q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.03)
            else:raise AssertionError('Battery icon unreachable')
            q.monitor('mouse_button 1');time.sleep(.1);q.monitor('mouse_button 0');time.sleep(.3)
        # Scan the compact right-hand tray so this also tolerates font changes.
        for x in range(1270,900,-max(8,bar//2)):
            click(x,800-bar//2)
            if int.from_bytes(read(q,popup_address,4),'little')==6:break
        else:raise AssertionError('Status group did not open Quick Settings')
        click(1280-360-8+100,800-bar-322-8+293)
        assert int.from_bytes(read(q,popup_address,4),'little')==4
        q.command('screendump',{'filename':str(smoke.OUT/'battery-popup.ppm')})
        q.monitor('sendkey esc');time.sleep(.5)
        assert int.from_bytes(read(q,popup_address,4),'little')==0
        # Keep the pointer off the glyph in visual regression captures.
        q.monitor('mouse_move -250 -100');time.sleep(.2)
        mailbox(1,1,2,10000,30000)
        wait(q,lambda s:s['percent']==60 and s['charging'] and s['ac'],'AC charging')
        time.sleep(.5)
        q.command('screendump',{'filename':str(smoke.OUT/'battery-charging.ppm')})
        mailbox(1,1,0,0,30000)
        wait(q,lambda s:s['percent']==60 and not s['charging'] and s['ac'],'AC idle')
        time.sleep(.5)
        q.command('screendump',{'filename':str(smoke.OUT/'battery-plugged.ppm')})
        # Firmware may leave DISCHARGING set above its restart threshold while
        # reporting no flow. Keep raw evidence and show Not charging on AC.
        mailbox(1,1,1,0,49000)
        wait(q,lambda s:s['percent']==98 and not s['discharging'] and not s['charging'] and s['ac'],'98% on AC, zero-rate discharge quirk')
        report=read(q,address('battery_acpi::report_text'),8192).split(b'\0')[0]
        assert b'state_bits=1\n' in report and b'present_rate=0\n' in report and b'interpreted_discharging=0\n' in report
        q.command('screendump',{'filename':str(smoke.OUT/'battery-near-full.ppm')})
        mailbox(1,1,1,10000,48000)
        wait(q,lambda s:s['percent']==96 and s['discharging'] and s['ac'],'Nonzero discharge on AC stays visible')
        mailbox(1,1,2,10000,47000)
        wait(q,lambda s:s['percent']==94 and s['charging'] and s['ac'],'Charging below near-full range')
        mailbox(0,1,1,10000,5000)
        wait(q,lambda s:s['percent']==10 and s['discharging'] and not s['ac'],'Low battery')
        time.sleep(.7);assert int.from_bytes(read(q,popup_address,4),'little')==4
        mailbox(0,1,1,10000,2000)
        wait(q,lambda s:s['percent']==4,'Critical battery')
        assert int.from_bytes(read(q,address('battery::warning'),4),'little')==2
        # Snapshot publication precedes compositor consumption of the alert.
        # Wait for the critical popup before dismissing it with Escape.
        deadline=time.monotonic()+5
        while time.monotonic()<deadline:
            if int.from_bytes(read(q,popup_address,4),'little')==4 and int.from_bytes(read(q,address('battery::alert'),4),'little')==0:break
            time.sleep(.1)
        else:raise AssertionError('Critical warning was not presented')
        q.monitor('sendkey esc');time.sleep(6)
        assert int.from_bytes(read(q,popup_address,4),'little')==0,'Dismissed warning reopened'
        mailbox(0,1,1,10000,2000,fail=1)
        wait(q,lambda s:s['percent']==-1 and not s['status_known'],'Malformed _BST')
        mailbox(0,0,0,0,0)
        wait(q,lambda s:s['present']==0 and s['detected']==1 and s['percent']==-1,'Removed battery')
        mailbox(0,1,1,10000,40000,full=80000)
        wait(q,lambda s:s['present']==1 and s['percent']==50,'Reinserted replacement battery')
        assert int.from_bytes(read(q,address('battery_acpi::info_reads'),8),'little')>info_count,'Replacement battery metadata was not refreshed'
        print('PASS: real AML status changes, cached _BIF fallback, stable estimates, charging/plug icons, warning latch, malformed readings and replacement metadata refresh',flush=True)
    finally:
        if channel:channel.close()
        q.close()


if __name__=='__main__':main()
