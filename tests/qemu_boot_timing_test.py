#!/usr/bin/env python3
"""Regression: real QEMU CPU choices retain paced splash and loaded wallpaper."""
from pathlib import Path
import shutil
import subprocess
import time
import qemu_storage_smoke as smoke
from qemu_network_common import wait_shell
from run_explorer_tests import save_png

ROOT,OUT=smoke.ROOT,smoke.OUT

def main():
    OUT.mkdir(exist_ok=True);seed=OUT/'boot-timing-seed.img';image=OUT/'boot-timing-test.img'
    assert seed.resolve().parent==OUT.resolve() and not seed.is_symlink()
    assert image.resolve().parent==OUT.resolve() and not image.is_symlink()
    subprocess.run(['python3','tools/make_usb_image.py','--output',str(seed),'--root-mib','192','--fresh'],check=True,stdout=subprocess.DEVNULL)
    symbols={p[-1]:int(p[0],16) for line in subprocess.check_output(['nm','-n','-C','wyzar'],text=True).splitlines() if len(p:=line.split())>=3}
    smoke.IMAGE=image;smoke.ISO_PATH=ROOT/'wyzar.iso'
    for cpu,cores,iso in [('qemu64',1,True),('max',1,True),('max',4,False)]:
        shutil.copyfile(seed,image);smoke.BOOT_ISO=iso;label=f'boot-timing-{cpu}-{cores}'
        q=smoke.Qemu(storage=True,extra_args=('-cpu',cpu,'-smp',str(cores),'-netdev','user,id=network','-device','rtl8139,netdev=network'))
        q.sock.settimeout(20)
        def memory(address,size):
            path=OUT/'boot-timing-state.bin';q.command('stop')
            try:assert not q.monitor(f'memsave 0x{address:x} {size} "{path}"');return path.read_bytes()
            finally:q.command('cont')
        def number(address,size=8):return int.from_bytes(memory(address,size),'little')
        try:
            for _ in range(180):
                time.sleep(.5)
                try:log=q.capture(label)
                except AssertionError:continue
                if '[wm] Shell task started inside WM frame.' in log:break
            else:raise AssertionError(label+': boot stalled')
            wait_shell(number,symbols)
            assert '[storage] WYZARDATA mounted as root /.' in log
            assert '[wallpaper] Loaded disk asset into RAM.' in log
            assert '[wallpaper] Disk read timed out' not in log
            assert log.index('[wallpaper] Loaded disk asset into RAM.')<log.index('[wm] Shell task started inside WM frame.')
            hz=number(symbols['tsc_hz']);measured=number(symbols['g_usb_tsc_frequency'])
            frame_ticks=number(symbols['g_boot_splash_frame_ticks'])
            assert measured==hz and frame_ticks==hz//30 and hz>=1000000,(label,hz,measured,frame_ticks)
            assert number(symbols['g_wallpaper']) and not number(symbols['g_boot_splash_active'],1)
            q.command('screendump',{'filename':str(OUT/(label+'.ppm'))});save_png(OUT/(label+'.ppm'),OUT/(label+'.png'))
            print(f'PASS: {cpu}/{cores} CPUs, calibrated splash interval and driver deadlines agree, wallpaper loaded before desktop, shell ready',flush=True)
        finally:
            try:q.close()
            except (TimeoutError,subprocess.TimeoutExpired):q.proc.kill();q.proc.wait(timeout=5)

if __name__=='__main__':main()
