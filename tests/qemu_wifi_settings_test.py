#!/usr/bin/env python3
"""Taskbar Wi-Fi popup -> actual Settings Wi-Fi page; disposable UI state only."""
import struct
import time
import qemu_storage_smoke as smoke
from qemu_debug_memory import DebugMemory
from qemu_network_common import wait_shell,wait_task
from qemu_wifi_handshake_test import symbols,layout

def main():
    k=symbols(smoke.ROOT/'wyzar');u=symbols(smoke.ROOT/'build/settings.elf');o=layout()
    smoke.BOOT_ISO=True;smoke.ISO_PATH=smoke.ROOT/'wyzar.iso'
    q=smoke.Qemu(storage=False,extra_args=('-nic','none','-cpu','max','-gdb','tcp:127.0.0.1:45456'))
    def read(address,size):
        q.command('stop')
        try:
            with_memory=DebugMemory()
            try:return with_memory.read(address,size)
            finally:with_memory.close()
        finally:q.command('cont')
    def number(address,size=8):return int.from_bytes(read(address,size),'little')
    def write(address,data):
        q.command('stop')
        try:
            memory=DebugMemory()
            try:memory.write(address,data)
            finally:memory.close()
        finally:q.command('cont')
    def click(x,y):
        for _ in range(90):
            dx=x-number(k['g_mouse_x'],4);dy=y-number(k['g_mouse_y'],4)
            if abs(dx)<2 and abs(dy)<2:break
            q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.02)
        else:raise AssertionError('Pointer did not reach Wi-Fi control')
        q.monitor('mouse_button 1');time.sleep(.08);q.monitor('mouse_button 0');time.sleep(.15)
    try:
        for _ in range(100):
            time.sleep(.5)
            try:log=q.capture('wifi-tray-boot')
            except AssertionError:continue
            if '[wm] Shell task started inside WM frame.' in log:break
        else:raise AssertionError('Wi-Fi tray test did not boot')
        wait_shell(number,k)
        header=(smoke.OUT/'wifi-tray-boot.ppm').read_bytes().split(b'\n',3);width,height=map(int,header[1].split())
        # A debugger-controlled presence flag exposes only the presentation.
        # No Intel device, radio, credentials or product test hook is created.
        write(k['wm_wifi_present'],b'\x01');write(k['g_needs_refresh'],b'\x01')
        taskbar=number(k['g_taskbar_h'],4)
        for x in range(width-20,max(0,width-400),-16):
            click(x,height-taskbar//2)
            if number(k['g_taskbar_popup'],4)==5:break
        else:raise AssertionError('Wi-Fi tray icon did not open its popup')
        q.capture('wifi-tray-popup')
        anchor=number(k['g_taskbar_anchor'],4);left=min(anchor,width-326);top=height-taskbar-152
        # Present synthetic samples through the normal status refresh path.
        table=k['wifi::scan_cache']+o['ScanCache_table']
        bss=table+o['ScanTable_entries']
        write(bss+o['Bss_ssid'],b'FixtureNet')
        write(bss+o['Bss_ssid_length'],struct.pack('<I',10))
        write(table+o['ScanTable_count'],struct.pack('<I',1))
        write(k['wifi::connected'],b'\x01')
        write(k['wifi::selected_wireless'],b'\x01')
        write(k['wifi::data_pipe']+o['DataPipe_info']+o['DataInfo_flags'],struct.pack('<I',7))
        def sample(dbm,name):
            write(bss+o['Bss_signal_dbm'],struct.pack('<i',dbm))
            time.sleep(.85)
            q.capture(name)
            pixels=(smoke.OUT/(name+'.ppm')).read_bytes().split(b'\n',3)[3]
            return b''.join(pixels[(y*width+anchor)*3:(y*width+anchor+taskbar)*3]
                            for y in range(height-taskbar,height))
        assert sample(-48,'wifi-tray-strong')!=sample(-80,'wifi-tray-weak'),'Signal change did not repaint the tray'
        write(k['wifi::selected_wireless'],b'\x00')
        write(k['wifi::connected'],b'\x00')
        write(table+o['ScanTable_count'],bytes(4))
        # The disposable VM has no NIC. Seed only the availability snapshot.
        write(k['wifi::found'],bytes([1]))
        write(k['wifi::result']+2,bytes([1,1]))
        time.sleep(.75)
        for disabled in (1,0):
            click(left+290,top+19)
            time.sleep(.45)
            assert number(k['wifi::disabled'],1)==disabled
            assert number(k['g_taskbar_popup'],4)==5
            if disabled:q.capture('wifi-tray-off')
        write(k['wifi::found'],bytes([0]))
        write(k['wifi::result']+2,bytes(2))
        click(left+40,top+90)
        task=wait_task(number,read,k,o['task_next'],o['task_exec'],'/bin/settings.wiz')
        cr3=number(task+o['task_cr3'],8)&~4095
        def user_number(address,size):
            table=cr3
            for shift in (39,30,21,12):
                entry=number(0xffff800000000000+table+((address>>shift)&511)*8,8);assert entry&1;table=entry&0x000ffffffffff000
            return number(0xffff800000000000+table+(address&4095),size)
        for _ in range(100):
            if user_number(u['settings_page'],4)==3 and user_number(u['settings_network_settings']+o['Settings_wireless'],1):break
            time.sleep(.05)
        else:raise AssertionError('Tray launch did not select the Settings Wi-Fi page')
        q.capture('wifi-tray-settings')
        print('PASS: Wi-Fi tray icon/popup, retained panel hit testing and actual desktop launch into Settings -> Network -> Wi-Fi',flush=True)
    finally:q.close()

if __name__=='__main__':main()
