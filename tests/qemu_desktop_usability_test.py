#!/usr/bin/env python3
"""Exercise live Wyzar shell shortcuts on regular IMG with QEMU snapshot."""
import struct,subprocess,time
from pathlib import Path
import qemu_storage_smoke as smoke
ROOT=smoke.ROOT
smoke.IMAGE=ROOT/'wyzar-usb.img'
symbols={p[-1]:int(p[0],16) for line in subprocess.check_output(['nm','-n','-C',str(ROOT/'wyzar')],text=True).splitlines() if len(p:=line.split())>=3}
q=smoke.Qemu(resolution=(1280,800),memory='512M',extra_args=('-snapshot','-nic','none'),monitor_port=45689)
def mem(addr,n):
    p=smoke.OUT/'desktop-usability-state.bin'
    assert not q.monitor(f'memsave 0x{addr:x} {n} "{p}"')
    return p.read_bytes()
def scalar(name):
    return struct.unpack('<i',mem(symbols[name],4))[0]
def windows():
    q.command('stop')
    try:
        count=scalar('g_window_count');items={}
        if not count:return items
        assert 0<count<=32
        for ptr in struct.unpack('<'+'Q'*count,mem(symbols['g_window_list'],count*8)):
            if not ptr:continue
            d=mem(ptr,344);name=d[4:68].split(b'\0')[0].decode(errors='replace')
            ident=struct.unpack_from('<I',d)[0];rect=struct.unpack_from('<4i',d,324)
            items[ident]=(name,rect)
        return items
    finally:q.command('cont')
def wait(pred,label,secs=30):
    deadline=time.monotonic()+secs
    while time.monotonic()<deadline:
        val=pred()
        if val:return val
        time.sleep(.2)
    raise AssertionError(f'{label} timed out: {windows()}; focus={scalar("g_focused_win_id")}; desktop={scalar("g_desktop_workspace")}')
def key(s):
    result=q.monitor('sendkey '+s+' 100')
    assert not result,result
    time.sleep(.35)
def modifier(qcode,down):
    q.command('input-send-event',{'events':[{'type':'key','data':{'down':down,'key':{'type':'qcode','data':qcode}}}]})
    time.sleep(.15)
def move(x,y):
    for _ in range(80):
        dx=x-scalar('g_mouse_x');dy=y-scalar('g_mouse_y')
        if abs(dx)<=2 and abs(dy)<=2:return
        q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.05)
    raise AssertionError('Mouse position not reached')
def click(x,y):
    move(x,y);q.monitor('mouse_button 1');time.sleep(.1);q.monitor('mouse_button 0');time.sleep(.25)
def mixer():
    d=mem(symbols['g_audio_mixer'],8)
    return struct.unpack_from('<I',d)[0],bool(d[4])
try:
    for i in range(75):
        time.sleep(1)
        try:logs=q.capture('desktop-usability-boot')
        except AssertionError:continue
        if '[init] Decoupled terminal boot.' in logs:break
    else:raise AssertionError('Boot timeout')
    time.sleep(2)
    original=scalar('g_focused_win_id')
    print('Boot focus',original,windows(),flush=True)
    q.type('run /bin/notepad.wiz\n',3)
    notepad=wait(lambda:next((id for id,(title,_) in windows().items() if 'Notepad' in title),0),'Notepad opens')
    x,y,w,h=windows()[notepad][1]
    for i in range(80):
        dx=x+80-scalar('g_mouse_x');dy=y-12-scalar('g_mouse_y')
        if abs(dx)<=2 and abs(dy)<=2:break
        q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}');time.sleep(.05)
    else:raise AssertionError('Mouse position not reached')
    q.monitor('mouse_button 1');time.sleep(.15);q.monitor('mouse_button 0')
    wait(lambda:scalar('g_focused_win_id')==notepad,'Notepad focus')
    full=windows()[notepad][1]
    print('Notepad initial',full,flush=True)
    # Hold Alt, browse actual thumbnails without committing focus, and release.
    modifier('alt',True);modifier('tab',True);modifier('tab',False)
    wait(lambda:scalar('g_taskbar_popup')==7,'Alt+Tab visual switcher')
    assert scalar('g_focused_win_id')==notepad
    q.capture('desktop-flyout-alt-tab')
    chosen=scalar('g_alt_tab_index'); n=scalar('g_alt_tab_count')
    modifier('tab',True);modifier('tab',False)
    wait(lambda:scalar('g_alt_tab_index')==(chosen+1)%n,'Second held-Alt Tab browses')
    modifier('shift',True);modifier('tab',True);modifier('tab',False);modifier('shift',False)
    wait(lambda:scalar('g_alt_tab_index')==chosen,'Shift Tab reverses while Alt held')
    assert scalar('g_focused_win_id')==notepad
    modifier('alt',False)
    wait(lambda:scalar('g_focused_win_id')!=notepad and scalar('g_focused_win_id')>0,'Alt release commits')
    assert scalar('g_taskbar_popup')==0
    switched=scalar('g_focused_win_id')
    key('alt-tab');wait(lambda:scalar('g_focused_win_id')==notepad,'Alt+Tab returns')
    modifier('alt',True);modifier('tab',True);modifier('tab',False)
    wait(lambda:scalar('g_taskbar_popup')==7,'Alt+Tab opens again')
    modifier('esc',True);modifier('esc',False);modifier('alt',False)
    assert scalar('g_taskbar_popup')==0 and scalar('g_focused_win_id')==notepad
    key('meta_l-tab');wait(lambda:scalar('g_taskbar_popup')==8,'Task View opens')
    assert scalar('g_workspace_count')==1 and scalar('g_desktop_workspace')==0
    q.capture('desktop-flyout-task-view')
    before=scalar('g_view_selected')
    key('right');wait(lambda:scalar('g_view_selected')!=before,'Task View arrow selects window')
    selected=scalar('g_view_selected')
    target=struct.unpack('<i',mem(symbols['g_view_ids']+selected*4,4))[0]
    key('ret');wait(lambda:scalar('g_focused_win_id')==target and scalar('g_taskbar_popup')==0,'Task View activates selected window')
    key('alt-tab');wait(lambda:scalar('g_focused_win_id')==notepad,'Alt+Tab restores Notepad')
    desk_x=6+scalar('g_sb_w')+(scalar('g_taskbar_h')-10)//6+(scalar('g_taskbar_h')-10)*3//4
    click(desk_x,778);wait(lambda:scalar('g_taskbar_popup')==8,'Task View button beside Start')
    second=struct.unpack('<i',mem(symbols['g_view_ids']+4,4))[0]
    click(640,260);wait(lambda:scalar('g_focused_win_id')==second and scalar('g_taskbar_popup')==0,'Pointer activates actual window card')
    key('alt-tab');wait(lambda:scalar('g_focused_win_id')==notepad,'Notepad returns after pointer selection')
    key('meta_l-left')
    left=wait(lambda:(r if (r:=windows()[notepad][1])[0]==0 and r[2]==640 else 0),'Left snap')
    q.capture('desktop-usability-snap-left')
    key('meta_l-right')
    right=wait(lambda:(r if (r:=windows()[notepad][1])[0]==640 and r[2]==640 else 0),'Right snap')
    key('meta_l-down');wait(lambda:windows()[notepad][1]==full,'Snap restore')
    # Drag the title to the edge, then verify restore retains the original
    # onscreen rectangle instead of the offscreen preview position.
    move(full[0]+80,full[1]-12)
    q.monitor('mouse_button 1');time.sleep(.15)
    for i in range(80):
        dx=1-scalar('g_mouse_x')
        if abs(dx)<=2:break
        q.monitor(f'mouse_move {max(-80,min(80,dx))} 0');time.sleep(.05)
    else:raise AssertionError('Drag did not reach edge')
    q.monitor('mouse_button 0');time.sleep(.4)
    wait(lambda:windows()[notepad][1][0]==0 and windows()[notepad][1][2]==640,'Mouse snap')
    key('meta_l-down');wait(lambda:windows()[notepad][1]==full,'Mouse snap safe restore')
    # Start with a single desktop. Create the other three before exercising wrap.
    for n in range(2,5):
        key('meta_l-tab')
        wait(lambda:scalar('g_taskbar_popup')==8,'Open Task View')
        click(987,506 if n==2 else 412)
        wait(lambda:scalar('g_workspace_count')==n and scalar('g_desktop_workspace')==n-1,'Add desktop')
    key('ctrl-meta_l-right');wait(lambda:scalar('g_desktop_workspace')==0,'Wrap to Desktop 1')
    key('ctrl-meta_l-right');wait(lambda:scalar('g_desktop_workspace')==1,'Desktop 2')
    assert scalar('g_focused_win_id')==-1
    assert notepad in windows()
    q.capture('desktop-usability-workspace-2')
    key('ctrl-meta_l-left');wait(lambda:scalar('g_desktop_workspace')==0,'Desktop 1')
    wait(lambda:scalar('g_focused_win_id')==notepad,'Focus retained')
    key('shift-meta_l-right');wait(lambda:scalar('g_desktop_workspace')==1,'Move Notepad to Desktop 2')
    wait(lambda:scalar('g_focused_win_id')==notepad,'Moved window active')
    key('meta_l-a');wait(lambda:scalar('g_taskbar_popup')==6,'Quick settings open')
    q.capture('desktop-flyout-quick-settings')
    key('tab');wait(lambda:scalar('g_quick_selected')==1,'Keyboard navigation')
    volume,muted=mixer();key('ret');wait(lambda:mixer()[1]!=muted,'Actual audio mute control')
    for _ in range(3):key('tab')
    wait(lambda:scalar('g_quick_selected')==4,'Volume slider focus')
    key('left');wait(lambda:mixer()==(max(0,volume-5),False),'Keyboard volume slider')
    # Direct mouse slider at 1280x800; panel geometry is shared with painter.
    click(1110,715);wait(lambda:55<=mixer()[0]<=65,'Pointer volume slider')
    q.capture('desktop-flyout-volume-slider')
    key('esc');wait(lambda:scalar('g_taskbar_popup')==0,'Dismiss panel')
    # The grouped status icon (speaker) opens the same quick controls.
    click(1174,778);wait(lambda:scalar('g_taskbar_popup')==6,'Grouped tray Quick Settings')
    key('esc')
    key('meta_l-n');wait(lambda:scalar('g_taskbar_popup')==9,'Separate notification center')
    q.capture('desktop-flyout-notifications');key('esc')
    key('meta_l-tab');wait(lambda:scalar('g_taskbar_popup')==8,'Task View on moved workspace')
    key('tab');wait(lambda:mem(symbols['g_view_on_desktops'],1)!=b'\x00','Desktop selector focus')
    key('right');key('ret');wait(lambda:scalar('g_desktop_workspace')==2 and scalar('g_taskbar_popup')==0,'Task View switches desktops')
    key('ctrl-meta_l-left');wait(lambda:scalar('g_desktop_workspace')==1,'Moved desktop returns')
    key('ctrl-meta_l-left');wait(lambda:scalar('g_desktop_workspace')==0,'Original workspace returns')
    assert scalar('g_focused_win_id')!=notepad
    key('ctrl-meta_l-right');wait(lambda:scalar('g_focused_win_id')==notepad,'Moved window preserved')
    # Four remaining windows on Desktop 1 give two rows of previews.
    key('ctrl-meta_l-left');wait(lambda:scalar('g_desktop_workspace')==0,'Return to Desktop 1')
    click(desk_x,778);wait(lambda:scalar('g_taskbar_popup')==8,'Desktop selector opens')
    click(536,595);wait(lambda:scalar('g_desktop_workspace')==1 and scalar('g_taskbar_popup')==0,'Click Desktop 2')
    q.capture('desktop-button-switch')
    key('meta_l-tab');wait(lambda:scalar('g_taskbar_popup')==8,'Task View for creation')
    click(987,412)
    wait(lambda:scalar('g_workspace_count')==5 and scalar('g_desktop_workspace')==4,'New desktop button')
    assert scalar('g_focused_win_id')==-1
    key('meta_l-tab');q.capture('desktop-fifth')
    click(868,412);click(310,510)
    wait(lambda:scalar('g_desktop_workspace')==0,'Browse previous desktops')
    key('ctrl-meta_l-d')
    wait(lambda:scalar('g_workspace_count')==6 and scalar('g_desktop_workspace')==5,'Keyboard creation')
    key('ctrl-meta_l-right');key('ctrl-meta_l-right')
    wait(lambda:scalar('g_desktop_workspace')==1 and scalar('g_focused_win_id')==notepad,'Wrap and retain original window')
    for number in range(7,11):
        key('meta_l-tab')
        wait(lambda:scalar('g_taskbar_popup')==8,'Show desktop controls')
        click(987,412)
        wait(lambda:scalar('g_desktop_workspace')==number-1,'Create Desktop '+str(number))
    assert scalar('g_workspace_count')==10
    key('meta_l-tab');q.capture('desktop-tenth')
    ids=set(windows())
    for n in range(10,1,-1):
        slot=min(n,4)-1
        click(408+210*slot,450)
        wait(lambda:scalar('g_workspace_count')==n-1 and scalar('g_desktop_workspace')==n-2,'Close desktop '+str(n))
        assert set(windows())==ids and scalar('g_taskbar_popup')==8
    assert scalar('g_focused_win_id')==notepad and scalar('g_view_count')==len(ids)
    q.capture('desktop-merged')
    # The last desktop has no X. Click that corner to activate it.
    click(408,544)
    assert scalar('g_workspace_count')==1 and scalar('g_taskbar_popup')==0
    key('ctrl-meta_l-d');wait(lambda:scalar('g_workspace_count')==2,'Create next desktop')
    key('meta_l-tab');move(408,450);time.sleep(.3);q.capture('desktop-close-hover')
    click(408,450)
    wait(lambda:scalar('g_workspace_count')==1 and scalar('g_desktop_workspace')==0,'Remove first desktop')
    assert set(windows())==ids and scalar('g_view_count')==len(ids)
    key('esc')
    print(f'PASS: real shell boot, Alt+Tab ({notepad}<->{switched}), snap {left}/{right}, restored rectangle {full}, dynamic workspaces through Desktop 10, move, visual Alt+Tab and Task View, live tiles/slider, notifications and keyboard/mouse navigation',flush=True)
except BaseException:
    q.capture('desktop-usability-failure');raise
finally:q.close()
