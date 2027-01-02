"""Boot the regular image in snapshot mode. Only key events drive the UI."""
from pathlib import Path
import time,struct,subprocess,sys
import qemu_storage_smoke as smoke
smoke.IMAGE=smoke.ROOT/'wyzar-usb.img'
smoke.BOOT_ISO='--iso' in sys.argv
out=smoke.OUT/('keys-iso' if smoke.BOOT_ISO else 'keys-usb')
extended='--extended' in sys.argv
if extended:out=out.with_name(out.name+'-extended')
out.mkdir(exist_ok=True)
symbols={p[-1]:int(p[0],16) for line in subprocess.check_output(['nm','-n','-C','wyzar'],text=True).splitlines() if len(p:=line.split())>=3}
q=smoke.Qemu(resolution=(1280,800),memory='1536M',extra_args=('-snapshot','-cpu','max','-nic','none'),monitor_port=45762+int(smoke.BOOT_ISO))
def read(addr,n):
    p=out/'state.bin'
    assert not q.monitor(f'memsave 0x{addr:x} {n} "{p}"')
    return p.read_bytes()
def scalar(name):
    return int.from_bytes(read(symbols[name],4),'little',signed=True)
def focused():
    n=scalar('g_window_count')
    if not 0<n<=32:return ''
    ident=scalar('g_focused_win_id')
    for ptr, in struct.iter_unpack('<Q',read(symbols['g_window_list'],8*n)):
        if ptr:
            d=read(ptr,68)
            if int.from_bytes(d[:4],'little')==ident:return d[4:].split(b'\0')[0].decode(errors='replace')
    return ''
def action(keys,label,delay=.6):
    for k in keys.split():
        if k.startswith('+'):time.sleep(float(k[1:]));continue
        assert not q.monitor('sendkey '+k+' 85')
        time.sleep(.28)
    time.sleep(delay)
    q.command('screendump',{'filename':str(out/(label+'.ppm'))})
    title,popup,bar=focused(),scalar('g_taskbar_popup'),scalar('g_bar_focus')
    print(label,title,popup,bar,flush=True)
    if label=='fallback':assert bar==0
    if label in ('power','dismiss'):
        assert bool(read(symbols['g_menu_power_open'],1)[0])==(label=='power')
    if label=='taskbar':assert bar==1
    if label=='start':assert read(symbols['g_menu_open'],1)==b'\1'
    assert popup=={'quick':6,'quickpower':6,'notifications':9,'tasks':8}.get(label,0),label
    expected={
        'Settings':'settings about wallpaper', 'Notepad':'notepad menu saved reopened switch prompt restored',
        'Open':'open viewerpicker pickerreturn', 'Save As':'save filename', 'File Explorer':'explorer address more sidebar devices trash tools context properties',
        'Wyzar Quill':'quill quillmenu ribbon fonts format', 'Wyzar Ledger':'ledger ledgermenu grid ledgerribbon cells',
        'Image Viewer':'viewer', 'Task Manager':'manager',
        'File Search':'search results', 'Archive Manager':'archive archivebar options details',
        'Browser':'chrome tabs'
    }
    for name,labels in expected.items():
        if label in labels.split():assert name==title,(label,name,title)
try:
    for _ in range(90):
        time.sleep(1)
        try:
            if '[init] Decoupled terminal boot.' in q.capture(out.name+'/boot'):break
        except AssertionError:pass
    else:raise RuntimeError('boot timeout')
    time.sleep(2)
    if extended:
        action('ctrl-alt-spc','fallback')
        action('shift-tab shift-tab ret tab tab','quickpower')
        # Open and dismiss only. Never send activation to a power item.
        action('ret','power')
        action('esc','dismiss')
        action('ctrl-esc +1 ctrl-esc e x p l o r e r ret +3 f6 down','sidebar')
        action('down down down down right','devices')
        action('end','trash')
        action('f6 tab','tools')
        action('esc down alt-c','context')
        action('up ret','properties')
        action('esc alt-f4 +1 ctrl-esc q u i l l ret +3 f6 tab tab','ribbon')
        action('shift-tab shift-tab ret down','fonts')
        action('esc shift-f6 ret tab','format')
        action('esc alt-f4 +1 ctrl-esc l e d g e r ret +3 f6 tab','ledgerribbon')
        action('esc shift-f6 ret shift-tab shift-tab','cells')
        action('esc alt-f4 +1 ctrl-esc f i l e spc s e a r c h ret','search',3)
        action('ctrl-f r u n dot z i p ret +2 down','results')
        action('ret','archive',4)
        action('f6 shift-tab','archivebar')
        action('ret down','options')
        action('up ret','details')
        action('esc alt-f4 +1 ctrl-esc b r o w s e r ret +5 f6 tab','chrome')
        action('shift-tab shift-tab','tabs')
        sys.exit(0)
    action('meta_l-t right','taskbar')
    action('shift-tab ret tab tab','start')
    action('esc esc meta_l-i','settings',3)
    action('esc up ret','about')
    action('shift-tab down ret','wallpaper')
    action('alt-f4 meta_l-a tab','quick')
    action('esc meta_l-n','notifications')
    action('esc ctrl-esc n o t e p a d ret','notepad',3)
    action('alt-f down','menu')
    action('esc k e y s ctrl-s','save',2)
    action('k b d 9 3 dot t x t tab','filename')
    action('shift-tab ret','saved',2)
    action('ctrl-o ctrl-l slash h o m e slash k b d 9 3 dot t x t ret','open',1)
    action('ret','reopened',1)
    action('meta_l-i +2 meta_l-tab right','tasks')
    action('esc alt-tab','switch')
    action('ret a alt-f4 shift-tab','prompt')
    action('esc','restored')
    action('ctrl-esc e x p l o r e r ret','explorer',3)
    action('down tab','address')
    action('shift-tab alt-m down','more')
    action('esc alt-f4 ctrl-esc q u i l l ret','quill',3)
    action('alt-f tab','quillmenu')
    action('esc alt-f4 ctrl-esc l e d g e r ret','ledger',3)
    action('alt-f tab','ledgermenu')
    action('esc right tab shift-tab','grid')
    action('alt-f4 +1 ctrl-esc i m a g e ret +3 tab','viewer')
    action('ret','viewerpicker',1.5)
    action('alt-tab','pickerreturn',1)
    action('esc +1 alt-f4 +1 ctrl-shift-esc +3 down','manager')
finally:q.close()
