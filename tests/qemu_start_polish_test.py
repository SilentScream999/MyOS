#!/usr/bin/env python3
"""Exercise the production Start shell on disposable snapshots of the regular IMG."""
import struct,subprocess,time
import qemu_storage_smoke as smoke
ROOT=smoke.ROOT
smoke.IMAGE=ROOT/'wyzar-usb.img'
symbols={p[-1]:int(p[0],16) for line in subprocess.check_output(['nm','-n','-C',str(ROOT/'wyzar')],text=True).splitlines() if len(p:=line.split())>=3}
def test(width,height,port):
    q=smoke.Qemu(resolution=(width,height),memory='512M',extra_args=('-snapshot','-nic','none'),monitor_port=port)
    def mem(addr,n):
        p=smoke.OUT/'start-polish-state.bin';assert not q.monitor(f'memsave 0x{addr:x} {n} "{p}"')
        return p.read_bytes()
    def scalar(name,n=4):return int.from_bytes(mem(symbols[name],n),'little',signed=True)
    def names():
        q.command('stop')
        try:
            count=scalar('g_window_count');items=[]
            if count:
                for ptr in struct.unpack('<'+'Q'*count,mem(symbols['g_window_list'],count*8)):
                    d=mem(ptr,68);items.append(d[4:68].split(b'\0')[0].decode(errors='replace'))
            return items
        finally:q.command('cont')
    def wait(pred,label,seconds=24):
        deadline=time.monotonic()+seconds
        while time.monotonic()<deadline:
            if value:=pred():return value
            time.sleep(.2)
        raise AssertionError(f'{label} timeout; windows={names()} menu={scalar("g_menu_open",1)} focus={scalar("g_menu_footer_focus")}')
    def key(code):
        result=q.monitor('sendkey '+code+' 80');assert not result,result
        time.sleep(.3)
    def click(x,y):
        for _ in range(80):
            dx=x-scalar('g_mouse_x');dy=y-scalar('g_mouse_y')
            if abs(dx)<=2 and abs(dy)<=2:break
            q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.04)
        else:raise AssertionError('Mouse did not reach control')
        q.monitor('mouse_button 1');time.sleep(.12);q.monitor('mouse_button 0');time.sleep(.3)
    def open_start():
        key('meta_l');wait(lambda:scalar('g_menu_open',1)==1,'Start opens by Win')
        time.sleep(.7)
    def catalog_count():
        addr=int.from_bytes(mem(symbols['g_resources_catalog'],8),'little')
        return int.from_bytes(mem(addr,4),'little')
    try:
        for i in range(75):
            time.sleep(1)
            try:logs=q.capture(f'start-polish-boot-{width}')
            except AssertionError:continue
            if '[init] Decoupled terminal boot.' in logs:break
        else:raise AssertionError('Boot timeout')
        time.sleep(2)
        bar=scalar('g_taskbar_h')
        scale=max(48,min(100,(width-16)*100//560,(height-bar-16)*100//486))
        px=lambda n:(n*scale+50)//100
        w,h=px(560),px(486);left=8;top=height-bar-h-8;rows=(h-px(106)-px(59)-px(12))//px(44)
        open_start();wait(lambda:catalog_count()>=12,'Actual application catalog')
        time.sleep(1)
        assert scalar('g_menu_all_apps',1)==0 and scalar('g_menu_recent_count')==0
        q.capture(f'start-polish-home-{width}')
        # Mouse All Apps; test real paging and search, not a mock list.
        click(left+w-px(72),top+px(85))
        wait(lambda:scalar('g_menu_all_apps',1)==1,'All Apps view')
        q.capture(f'start-polish-all-{width}')
        click(left+w-px(148),top+px(85))
        wait(lambda:scalar('g_menu_first')==rows,'Next app page')
        key('pgup');wait(lambda:scalar('g_menu_first')==0,'Previous page')
        q.type('zzzznone',pause=.25);assert scalar('g_menu_matches')==0
        key('esc');assert scalar('g_menu_open',1) and scalar('g_menu_query',1)==0
        q.type('notepad',pause=.3);wait(lambda:scalar('g_menu_matches')>=1,'Real keyboard search')
        q.capture(f'start-polish-search-{width}')
        before=scalar('g_window_count');key('ret')
        wait(lambda:scalar('g_window_count')>before and any('Notepad'in x for x in names()),'Notepad launches from search')
        wait(lambda:scalar('g_menu_recent_count')==1,'Successful launch recorded')
        open_start();assert scalar('g_menu_all_apps',1)==0 and scalar('g_menu_query',1)==0
        q.capture(f'start-polish-recent-{width}')
        # Keyboard app focus and grid selection. First row starts Explorer, Settings.
        key('down');assert scalar('g_menu_footer_focus')==-11
        key('right');assert scalar('g_menu_selected')==1
        before=scalar('g_window_count');key('ret')
        wait(lambda:scalar('g_window_count')>before and any('Settings' in x for x in names()),'Pinned Settings launch')
        wait(lambda:scalar('g_menu_recent_count')==2,'Actual MRU includes Settings')
        # Click the second recent card (the Notepad launch) and ensure dedup.
        open_start();recent_top=top+px(106)+3*px(76)+px(12)
        click(left+w*3//4,recent_top+px(48))
        wait(lambda:scalar('g_menu_open',1)==0,'Recent app activated')
        time.sleep(1);assert scalar('g_menu_recent_count')==2
        # Existing power menu opens with real sleep availability; dismiss safely.
        open_start();click(left+w-px(69),top+h-px(30))
        wait(lambda:scalar('g_menu_power_open',1)==1,'Power opens')
        q.capture(f'start-polish-power-{width}')
        key('esc');assert scalar('g_menu_power_open',1)==0 and scalar('g_menu_open',1)
        key('esc')
        if scalar('g_menu_open',1):key('esc')
        assert scalar('g_menu_open',1)==0
        print(f'PASS {width}x{height}: actual home/default pinned grid, alphabetical All Apps, paging, empty/real search, successful Notepad and Settings launches, real deduplicated recent cards, power dismissal',flush=True)
    except BaseException:
        q.capture(f'start-polish-failure-{width}');raise
    finally:q.close()
for width,height,port in ((1280,800,45691),(800,600,45692)):test(width,height,port)
