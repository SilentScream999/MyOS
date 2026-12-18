#!/usr/bin/env python3
"""Check optional splash diagnostics and desktop handoff in a diskless guest.

Run after make iso with the matching BOOT_DIAGNOSTICS setting. Pass
--diagnostics for a diagnostic build; normal builds must leave the top clear.
"""
import argparse
from pathlib import Path
import re
import subprocess
import time
import qemu_storage_smoke as smoke
from run_explorer_tests import save_png


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--diagnostics',action='store_true')
    parser.add_argument('--no-pit',action='store_true',help='Exercise the local APIC timer fallback')
    parser.add_argument('--iso',type=Path,default=smoke.ROOT/'wyzar.iso')
    parser.add_argument('--kernel',type=Path,default=smoke.ROOT/'wyzar')
    args=parser.parse_args()
    smoke.OUT.mkdir(exist_ok=True)
    symbols=subprocess.check_output(['nm','-n','-C',str(args.kernel)],text=True).splitlines()
    addresses={name:next(int(line.split()[0],16) for line in symbols if line.split()[-1]==name)
               for name in ('g_boot_splash_active','g_desktop_ready','g_klog_buffer')}
    glyphs=re.findall(r'\{((?:\s*0x[0-9A-Fa-f]+,?){8})\s*\}',
                      (smoke.ROOT/'src/gui/font8x8_basic.h').read_text())
    characters={tuple(int(n,16) for n in re.findall(r'0x[0-9A-Fa-f]+',glyph)):chr(i)
                for i,glyph in enumerate(glyphs) if 32<=i<127}
    label='boot-splash-diagnostics' if args.diagnostics else 'boot-splash-normal'
    state=smoke.OUT/(label+'.bin');ppm=smoke.OUT/(label+'.ppm')
    smoke.BOOT_ISO=True;smoke.ISO_PATH=args.iso.resolve()
    extra=('-no-shutdown',)
    if args.no_pit:extra+=('-machine','pit=off')
    q=smoke.Qemu(storage=False,resolution=(1024,768),extra_args=extra)
    q.sock.settimeout(30)

    def memory(name,size):
        result=q.monitor(f'memsave 0x{addresses[name]:x} {size} "{state}"')
        return None if result else state.read_bytes()

    def line(data,width,y):
        def ink(x,y):return data[(y*width+x)*3:(y*width+x)*3+3]==b'\xc6\xd6\xee'
        result=''
        for x in range(8,min(width,648)-7,8):
            glyph=tuple(sum(ink(x+b,y+r)<<b for b in range(8)) for r in range(8))
            result+=characters.get(glyph,'?')
        return result.rstrip()

    seen=False;stages=set();ticks=set();saved=False
    try:
        deadline=time.monotonic()+60
        while time.monotonic()<deadline:
            assert q.command('query-status')['running'],'Guest stopped during boot'
            active=memory('g_boot_splash_active',1);ready=memory('g_desktop_ready',1)
            if active==b'\1':
                seen=True;q.command('screendump',{'filename':str(ppm)})
                # A handoff during capture is a desktop frame, not a splash
                # sample. Avoid pausing early firmware just to take a snapshot.
                if memory('g_boot_splash_active',1)!=b'\1':continue
                magic,dimensions,maximum,data=ppm.read_bytes().split(b'\n',3)
                assert magic==b'P6' and maximum==b'255'
                width=int(dimensions.split()[0])
                stage,counter=line(data,width,8),line(data,width,20)
                if args.diagnostics:
                    if stage.startswith('[boot] '):stages.add(stage)
                    match=re.fullmatch(r'Timer interrupt count: (\d+)',counter)
                    if match:ticks.add(int(match[1]))
                    if stages and match and not saved:
                        save_png(ppm,ppm.with_suffix('.png'));saved=True
                else:
                    assert not stage and not counter,(stage,counter)
            if ready==b'\1':
                assert memory('g_boot_splash_active',1)==b'\0','Splash remained active after desktop handoff'
                break
            time.sleep(.1)
        else:raise AssertionError('Desktop did not become ready')
        assert seen,'Did not observe the splash'
        if args.diagnostics:
            assert stages,'No readable boot stage on the splash'
            assert len(ticks)>1 and max(ticks)>min(ticks),'Displayed timer count did not advance'
        deadline=time.monotonic()+15
        while time.monotonic()<deadline:
            log=memory('g_klog_buffer',65536)
            if log and b'[wm] Shell task started inside WM frame.' in log:break
            time.sleep(.2)
        else:raise AssertionError('Shell did not start after desktop handoff')
        if args.no_pit:assert b'[timer] Local APIC interrupts verified.' in log
        if args.diagnostics:
            ps2=re.search(rb'PS/2 initialization \(ms, splash frames\):\n(\d+)\n(\d+)',log)
            gap=re.search(rb'Longest splash gap after calibration \(ms, timer IRQs, stage\):\n(\d+)\n(\d+)\n\[boot\] (.+)',log)
            assert ps2 and gap,'Missing splash timing report'
            elapsed,frames=map(int,ps2.groups())
            if elapsed>=250:
                assert frames>=2,'Splash stalled during PS/2 timeout'
            print(f'PS/2 {elapsed} ms, {frames} frames. Longest gap {int(gap[1])} ms, {int(gap[2])} IRQs during {gap[3].decode()}')
        else:
            assert b'Longest splash gap' not in log and b'PS/2 initialization (ms' not in log
        q.type('pwd\n',pause=.2)
        assert q.command('query-status')['running']
        print(f'PASS: {label}, stage text/timer visibility, desktop handoff and shell startup')
    finally:
        try:q.close()
        except (OSError,subprocess.TimeoutExpired):
            if q.proc.poll() is None:q.proc.kill();q.proc.wait(timeout=10)


if __name__=='__main__':main()
