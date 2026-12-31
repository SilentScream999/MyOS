#!/usr/bin/env python3
"""Exercise the existing 'wiz pin' command against the new home grid in a QEMU snapshot."""
from pathlib import Path
import struct,subprocess,time
import qemu_storage_smoke as smoke
ROOT=smoke.ROOT;smoke.IMAGE=ROOT/'wyzar-usb.img'
helper=smoke.OUT/'start-pin-layout.cpp';binary=helper.with_suffix('')
helper.write_text('#include <cstdio>\n#include <cstddef>\n#include "src/gui/resources.h"\n'
 'int main(){printf("%zu %zu %zu %zu %zu",sizeof(resources::Entry),offsetof(resources::Catalog,apps),offsetof(resources::App,exec),offsetof(resources::App,kind),offsetof(resources::App,name));}\n')
subprocess.run(['clang++','-std=c++20','-I.',str(helper),'-o',str(binary)],check=True)
entry_size,apps_at,exec_at,kind_at,name_at=map(int,subprocess.check_output([str(binary)]).split())
symbols={p[-1]:int(p[0],16) for line in subprocess.check_output(['nm','-n','-C',str(ROOT/'wyzar')],text=True).splitlines() if len(p:=line.split())>=3}
q=smoke.Qemu(resolution=(1280,800),memory='512M',extra_args=('-snapshot','-nic','none'),monitor_port=45693)
def mem(addr,n):
    p=smoke.OUT/'start-pin-state.bin';assert not q.monitor(f'memsave 0x{addr:x} {n} "{p}"');return p.read_bytes()
def num(name,n=4):return int.from_bytes(mem(symbols[name],n),'little',signed=True)
def registered():
    q.command('stop')
    try:
        catalog=int.from_bytes(mem(symbols['g_resources_catalog'],8),'little')
        count=int.from_bytes(mem(catalog,4),'little')
        if count==0:return []
        apps=int.from_bytes(mem(catalog+apps_at,8),'little')
        data=mem(apps,count*entry_size)
        out=[]
        for i in range(count):
            e=data[i*entry_size:(i+1)*entry_size]
            text=lambda at,n:e[at:at+n].split(b'\0')[0].decode(errors='replace')
            if text(kind_at,16)=='pinned':out.append((text(name_at,64),text(exec_at,256)))
        return sorted(out,key=lambda p:p[0].lower())
    finally:q.command('cont')
def key(k):
    assert not q.monitor('sendkey '+k+' 80');time.sleep(.3)
def click(x,y):
    for i in range(80):
        dx=x-num('g_mouse_x');dy=y-num('g_mouse_y')
        if abs(dx)<=2 and abs(dy)<=2:break
        q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.04)
    else:raise AssertionError('Mouse did not reach card')
    q.monitor('mouse_button 1');time.sleep(.12);q.monitor('mouse_button 0');time.sleep(.3)
try:
    for i in range(75):
        time.sleep(1)
        try:log=q.capture('start-pin-boot')
        except AssertionError:continue
        if '[init] Decoupled terminal boot.' in log:break
    else:raise AssertionError('Boot timeout')
    time.sleep(2)
    # The actual user's existing command, on QEMU's disposable overlay only.
    q.type('wiz pin /bin/archive_manager.wiz\n',3)
    time.sleep(5.3)
    key('meta_l')
    deadline=time.monotonic()+18
    while time.monotonic()<deadline:
        pins=registered()
        if ('Archive Manager','/bin/archive_manager.wiz') in pins:break
        time.sleep(.2)
    else:raise AssertionError(f'Real pin did not appear: {pins}')
    if pins[0]!=('Archive Manager','/bin/archive_manager.wiz'):
        raise AssertionError('Unexpected pre-existing pins in this disposable image; test will not activate another app')
    time.sleep(.8);q.capture('start-pin-real-registration')
    bar=num('g_taskbar_h');top=800-bar-486-8
    old=num('g_window_count');click(8+18+62,top+106+34)
    deadline=time.monotonic()+16
    while time.monotonic()<deadline:
        if num('g_window_count')>old and not num('g_menu_open',1):break
        time.sleep(.2)
    else:raise AssertionError('Real pinned card did not launch')
    print('PASS actual wiz pin registration, first home-grid card and live Archive Manager launch on snapshot',flush=True)
except BaseException:
    q.capture('start-pin-failure');raise
finally:q.close()
