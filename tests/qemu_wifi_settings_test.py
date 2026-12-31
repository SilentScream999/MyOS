#!/usr/bin/env python3
"""Taskbar Wi-Fi popup -> actual Settings Wi-Fi page; disposable UI state only."""
import struct
import sys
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
            if number(k['g_taskbar_popup'],4)==6:break
        else:raise AssertionError('Status group did not open Quick Settings')
        tray_x=x
        def quick_network():
            scale=max(50,min(number(k['g_font_scale_100'],4),(width-16)*100//360,(height-taskbar-16)*100//322))
            px=lambda n:(n*scale+50)//100
            left=width-px(360)-8;top=height-taskbar-px(322)-8
            click(left+px(72),top+px(80))
            assert number(k['g_taskbar_popup'],4)==5
        quick_network()
        def toggle_wifi():
            if number(k['g_taskbar_popup'],4)==5:
                click(tray_x,height-taskbar//2)
                if number(k['g_taskbar_popup'],4)==6:
                    q.monitor('sendkey esc 80');time.sleep(.25)
                assert number(k['g_taskbar_popup'],4)==0
            else:
                click(tray_x,height-taskbar//2)
                assert number(k['g_taskbar_popup'],4)==6
                quick_network()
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
        # No hardware worker runs in this VM. Supply its identity and the
        # parsed firmware capabilities, then let the popup queue a real job.
        def put(at,value):write(at,struct.pack('<I',value))
        cache=k['wifi::scan_cache'];session=k['wifi::session'];picker=k['wm_picker']
        toggle_wifi()
        owner=123456
        stub=k['wifi::data_transfer'] # unused until there is a data session
        put(stub+o['task_pid'],owner)
        write(k['wifi::service_thread'],struct.pack('<Q',stub))
        put(k['wifi::firmware_error'],0)
        write(k['wifi::runtime_valid'],bytes([1]))
        write(k['wifi::runtime_metadata']+12*4,struct.pack('<III',36,7,2))
        toggle_wifi()
        time.sleep(.8)
        assert number(picker+o['picker_owner'],4)==owner
        epoch=number(picker+o['picker_epoch'],4)
        assert epoch and number(session+o['Session_generation'],4)==epoch
        assert number(cache+o['ScanCache_state'],4)==1 and number(k['wifi::pending'],1)
        # Simulate a passive scan timeout before any results. The popup
        # must request a new epoch, without another click.
        write(k['wifi::pending'],bytes(1))
        put(session+o['Session_error'],28) # fw::scan_timeout
        put(session+o['Session_state'],4)
        put(cache+o['ScanCache_state'],3)
        write(k['wifi::busy'],bytes(1))
        for _ in range(30):
            if number(k['wifi::pending'],1):break
            time.sleep(.1)
        else:raise AssertionError('Popup did not retry a timed-out scan')
        assert number(picker+o['picker_epoch'],4)!=epoch
        epoch=number(picker+o['picker_epoch'],4)
        assert number(cache+o['ScanCache_generation'],4)==epoch
        print('PASS: timed-out survey retried under a new generation',flush=True)
        write(k['wifi::pending'],bytes(1))
        write(k['wifi::service_thread'],bytes(8))
        put(stub+o['task_pid'],0)
        print('PASS: opening the idle popup submitted a managed survey',flush=True)
        write(bss+o['Bss_ssid'],b'FixtureNet')
        put(bss+o['Bss_ssid_length'],10)
        write(session+o['Session_local_address'],bytes([2,6,7,8,9,10]))
        write(bss+o['Bss_bssid'],bytes([2,1,2,3,4,5]))
        rsn=bytes([48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2,0,0])
        write(bss+o['Bss_rsn_ie'],rsn);put(bss+o['Bss_rsn_bytes'],len(rsn))
        write(bss+o['Bss_hidden'],bytes([0]))
        write(bss+o['Bss_security'],bytes([3]))
        write(bss+o['Bss_initial_join_allowed'],bytes([1]))
        # Outside the default 5 GHz boost, a recent success within 4 dB
        # should still win. The host tests exercise how the driver learns it.
        put(bss+o['Bss_channel'],6)
        write(bss+o['Bss_signal_dbm'],struct.pack('<i',-64))
        other=bss+o['Bss_size']
        write(other,read(bss,o['Bss_size']))
        write(other+o['Bss_bssid'],bytes([2,1,2,3,4,6]))
        put(other+o['Bss_channel'],40)
        write(other+o['Bss_signal_dbm'],struct.pack('<i',-68))
        nearby=other+o['Bss_size']
        write(nearby,read(bss,o['Bss_size']))
        write(nearby+o['Bss_ssid'],b'NearbyWiFi')
        write(nearby+o['Bss_bssid'],bytes([2,1,2,3,4,7]))
        early=bytearray(52)
        early[:10]=b'FixtureNet'
        early[38:40]=bytes([10,3])
        struct.pack_into('<IiI',early,40,6,-56,0)
        write(cache+o['ScanCache_preview'],early)
        put(cache+o['ScanCache_preview_count'],1)
        time.sleep(.8)
        assert number(picker+o['picker_preview'],1) and number(picker+o['picker_count'],4)==1
        click(left+50,top-32+88)
        assert number(picker+o['picker_selected'],4)==0
        q.type('unsubmitted',pause=.2)
        assert number(picker+o['picker_length'],4)==11
        toggle_wifi()
        assert not number(k['g_taskbar_popup'],4)
        assert read(picker+o['picker_secret'],64)==bytes(64)
        assert number(picker+o['picker_count'],4)==1
        toggle_wifi()
        assert number(picker+o['picker_owner'],4)==owner
        assert number(picker+o['picker_epoch'],4)==epoch
        assert number(picker+o['picker_count'],4)==1
        print('PASS: reopen preserves running scan and wipes unsubmitted password',flush=True)
        click(left+50,top-32+88)
        assert number(picker+o['picker_selected'],4)==0
        q.type('fixturepass',pause=.2)
        assert number(picker+o['picker_length'],4)==11
        q.capture('wifi-tray-password')
        def observe(address,size,values):
            seen=set()
            for _ in range(100):
                seen.add(number(address,size))
                if values<=seen:return
                time.sleep(.075)
            raise AssertionError(f'Missing UI phases {values-seen}')
        observe(picker+o['picker_caret_visible'],1,{0,1})
        q.type('\n',pause=.2)
        time.sleep(.6)
        assert number(cache+o['ScanCache_preferred_length'],1)==10
        assert number(session+o['Session_owner'],4)==owner
        assert number(k['wifi::chosen_index'],4)==0xfffffffe
        # Change the order before the final scan. Row zero must not receive
        # the password just because it replaced our selected preview row.
        first=read(bss,o['Bss_size'])
        write(bss,read(nearby,o['Bss_size']))
        write(nearby,first)
        put(table+o['ScanTable_count'],4)
        put(k['wifi::association_summary'],1)
        put(k['wifi::recent_mask'],1<<1)
        put(cache+o['ScanCache_state'],2)
        try:service=wait_task(number,read,k,o['task_next'],o['task_exec'],'/share/system/wifi-service')
        except AssertionError:
            q.capture('wifi-handoff-failure')
            print('Owner/state/choice:',number(session+o['Session_owner'],4),number(session+o['Session_state'],4),number(k['wifi::chosen_index'],4))
            raise
        assert number(session+o['Session_owner'],4)==number(service+o['task_pid'],4)
        assert read(picker+o['picker_secret'],64)==bytes(64)
        for _ in range(100):
            if number(k['wifi::chosen_index'],4)==1:break
            time.sleep(.1)
        else:raise AssertionError('Popup service did not choose selected network')
        assert number(picker+o['picker_count'],4)==2
        assert number(picker+o['picker_awaiting'],1)
        # The standard UI test checks animation. Move directly to the
        # synthetic live link in switch mode before the handshake expires.
        if '--switch' not in sys.argv:observe(k['wm_wifi_phase'],4,{1,2,3,4})
        write(k['wifi::connected'],bytes([1]))
        write(k['wifi::selected_wireless'],bytes([1]))
        for attempt in range(2):
            time.sleep(.8)
            assert number(picker+o['picker_linked'],1)
            assert read(picker+o['picker_entries']+32,6)==bytes([2,1,2,3,4,6])
            assert number(picker+o['picker_count'],4)==2
            assert not number(picker+o['picker_owner'],4)
            assert number(session+o['Session_generation'],4)==epoch
            if not attempt:
                q.capture('wifi-tray-connected')
                click(left+50,top-64+88)
                assert number(picker+o['picker_selected'],4)==0xffffffff
                # Editing the second row must leave the running service alone.
                click(left+50,top-64+120)
                assert number(picker+o['picker_selected'],4)==1
                q.type('unsubmitted',pause=.2)
                assert number(picker+o['picker_length'],4)==11
                assert number(session+o['Session_generation'],4)==epoch
                assert number(k['wifi::selected_wireless'],1)
                toggle_wifi()
                assert read(picker+o['picker_secret'],64)==bytes(64)
                assert number(picker+o['picker_count'],4)==2
                toggle_wifi()
        print('PASS: connected mesh row, retained nearby network and safe reopen',flush=True)
        if '--switch' in sys.argv:
            # No device exists in this VM. Emulate only radio shutdown and a
            # reordered survey, leaving both real owner processes and UI live.
            put(stub+o['task_pid'],owner)
            write(k['wifi::service_thread'],struct.pack('<Q',stub))
            next_bss=read(bss,o['Bss_size'])
            click(left+50,top-64+120)
            assert number(picker+o['picker_selected'],4)==1
            q.type('anotherpass',pause=.2)
            assert number(session+o['Session_generation'],4)==epoch
            q.type('\n',pause=.1)
            for _ in range(40):
                replacement=number(k['wifi::switch_pid'],4)
                if replacement:break
                time.sleep(.05)
            assert replacement and number(k['wifi::stop_requested'],1)
            assert not number(k['wifi::pending'],1)
            assert read(picker+o['picker_secret'],64)==bytes(64)
            write(k['wifi::selected_wireless'],bytes(1))
            write(k['wifi::connected'],bytes(1))
            put(session+o['Session_state'],3)
            write(k['wifi::busy'],bytes(1))
            for _ in range(80):
                if number(k['wifi::pending'],1):break
                time.sleep(.05)
            else:raise AssertionError('Switch did not queue a new survey')
            assert number(session+o['Session_owner'],4)==replacement
            assert number(cache+o['ScanCache_preferred_length'],1)==10
            assert not number(k['wifi::switch_pid'],4)
            write(k['wifi::pending'],bytes(1))
            write(session+o['Session_local_address'],bytes([2,6,7,8,9,10]))
            write(bss,first)
            write(other,next_bss)
            put(table+o['ScanTable_count'],2)
            put(k['wifi::association_summary'],1)
            put(cache+o['ScanCache_state'],2)
            for _ in range(50):
                if number(k['wifi::chosen_index'],4)==1:break
                time.sleep(.1)
            else:raise AssertionError('Switch did not reselect by SSID from fresh results')
            print('PASS: direct switch, serialized owner replacement and fresh network selection')
            return
        write(k['wifi::selected_wireless'],bytes(1))
        write(k['wifi::connected'],bytes(1))
        time.sleep(.75)
        assert not number(picker+o['picker_linked'],1)
        assert not number(picker+o['picker_scan_pending'],1)
        assert number(picker+o['picker_count'],4)==2
        print('PASS: link loss retained the list without scheduling a competing survey',flush=True)
        # Model S3 after the worker has released the old survey. Keep the
        # actual service alive and reopen the popup before the wake retry.
        write(k['wifi::sleeping'],bytes([1]))
        put(session+o['Session_state'],6)
        write(k['wifi::busy'],bytes(1))
        put(cache+o['ScanCache_owner'],0)
        put(cache+o['ScanCache_state'],0)
        toggle_wifi()
        toggle_wifi()
        time.sleep(.6)
        write(k['wifi::sleeping'],bytes(1))
        for _ in range(50):
            if number(k['wifi::pending'],1):break
            time.sleep(.1)
        else:raise AssertionError('Wake did not queue service reconnect')
        assert number(session+o['Session_owner'],4)==number(service+o['task_pid'],4)
        assert not number(picker+o['picker_owner'],4)
        print('PASS: reopened popup defers to service reconnect after survey release',flush=True)
        write(k['wifi::pending'],bytes(1))
        put(session+o['Session_state'],3);write(k['wifi::busy'],bytes(1))
        time.sleep(.6)
        print('PASS: popup recent AP preference across a reordered dual-band mesh scan, masked input, buffer erasure and service launch',flush=True)
        write(k['wifi::found'],bytes([0]))
        write(k['wifi::result']+2,bytes(2))
        click(left+40,top+124)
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
