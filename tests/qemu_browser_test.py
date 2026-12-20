"""Boot an isolated snapshot. --public contacts example.org."""
from pathlib import Path
import datetime
import os
import sys
import subprocess
import time
import qemu_storage_smoke as smoke
from run_explorer_tests import save_png

OUT = smoke.OUT / 'browser'


def shot(q, name, check_log=None):
    # Separate temporary capture files even when several test guests
    # open the same screen (notably start and typed) at the same time.
    temporary = f'{name}-{os.getpid()}'
    log = q.capture('browser/' + temporary)
    ppm = OUT / (temporary + '.ppm')
    png = OUT / (temporary + '.png')
    save_png(ppm, png)
    png.replace(OUT / (name + '.png'))
    (OUT / (temporary + '.log')).replace(OUT / (name + '.log'))
    pixels = ppm.read_bytes().split(b'\n', 3)[3]
    # Keep the lossless PNG and guest log, not another 3 MiB per sample.
    ppm.unlink()
    assert 'PANIC' not in log, log[-600:]
    if check_log:
        check_log(log)
    return pixels


def key(q, code):
    assert not q.monitor('sendkey ' + code + ' 50')
    time.sleep(.16)


def warning_pixels(pixels):
    return sum(1 for y in range(632,650) for x in range(78,410)
                  for i in [(1280*y+x)*3]
                  if pixels[i] > 200 and pixels[i] > pixels[i+1]+35
                  and pixels[i] > pixels[i+2])


def has_paragraph(pixels):
    # Count ink in the document, including partially covered FreeType pixels.
    # Ignore chrome and the centered loading indicator.
    ink = sum(1 for y in range(153,495) for x in range(155,875)
              for i in [(1280*y+x)*3]
              if pixels[i]<155 and pixels[i+1]<155 and pixels[i+2]<175)
    return ink>800 and pixels.count(bytes.fromhex('efecf6'))<5000


def body(pixels):
    # Compare only the document, excluding the pointer, clock and CPU overlay.
    return b''.join(pixels[(1280*y+145)*3:(1280*y+885)*3]
                    for y in range(246,560) if not 392<=y<=425)


def move_pointer(q, x, y):
    symbols = {p[-1]:int(p[0],16) for line in subprocess.check_output(
        ['nm','-n',str(q.kernel)], text=True).splitlines()
        if len(p:=line.split())>=3 and p[-1] in ('g_mouse_x','g_mouse_y')}
    def coord(axis):
        path = OUT/f'pointer-{os.getpid()}'
        try:
            assert not q.monitor(f'memsave 0x{symbols["g_mouse_"+axis]:x} 4 "{path}"')
            return int.from_bytes(path.read_bytes(), 'little')
        finally:
            path.unlink(missing_ok=True)
    for _ in range(70):
        previous = coord('x'), coord('y')
        dx,dy = x-previous[0], y-previous[1]
        if abs(dx)<=2 and abs(dy)<=2:
            break
        q.monitor(f'mouse_move {max(-70,min(dx,70))} {max(-70,min(dy,70))}')
        # Don't queue duplicate relative motions when the guest is busy.
        for _ in range(8):
            time.sleep(.06)
            if (coord('x'), coord('y')) != previous:
                break
    else:
        raise AssertionError(f'Mouse at {previous} did not reach {(x,y)}')


def click(q, x, y):
    move_pointer(q, x, y)
    q.monitor('mouse_button 1')
    time.sleep(.1)
    q.monitor('mouse_button 0')
    time.sleep(.2)


def start_browser(q):
    symbols = {parts[-1]:int(parts[0],16) for line in subprocess.check_output(
        ['nm','-n','-C',str(q.kernel)],text=True).splitlines()
        if len(parts:=line.split())>=3}
    state = OUT/f'start-state-{os.getpid()}'
    def read(address, size):
        assert not q.monitor(f'memsave 0x{address:x} {size} "{state}"')
        return int.from_bytes(state.read_bytes(),'little')
    click(q,30,780)
    q.type('browser',pause=.4)
    try:
        q.command('stop')
        try:
            catalog=read(symbols['g_resources_catalog'],8)
            count=read(catalog,4)
            taskbar=read(symbols['g_taskbar_h'],4)
            assert read(symbols['g_menu_matches'],4)==1,'Start search did not find exactly one Browser'
        finally:q.command('cont')
    finally:state.unlink(missing_ok=True)
    shot(q,'main-start-menu')
    header=max(44,800*56//1080)+max(38,800*48//1080)
    row=max(26,800*38//1080);pad=max(10,800*14//1080)
    height=min(header+max(1,count)*row+2*pad+max(52,800*64//1080),800*740//1080)
    top=max(0,800-taskbar-height-800*4//1080)
    click(q,80,top+header+pad+row//2)
    time.sleep(2)


def boot(q, launch_link=False, launch_start=False):
    q.sock.settimeout(20)
    for _ in range(90):
        time.sleep(.5)
        try:
            log = q.capture('browser/boot')
        except AssertionError:
            continue
        if '[wm] Shell task started inside WM frame.' in log:
            break
    else:
        raise AssertionError('No shell')
    time.sleep(1)
    q.type('time rtc 0\n', pause=.6)
    if launch_link:
        q.type('open https', pause=.1)
        key(q, 'shift-semicolon')
        q.type('//example.org/\n', pause=2)
    elif launch_start:
        start_browser(q)
    else:
        q.type('run /bin/browser.wiz\n', pause=2)
    pixels = shot(q, 'start')
    assert pixels.count(bytes.fromhex('faf9fc')) > 100000, 'Browser did not open'
    if not launch_link:
        click(q, 300, 109)


def visit(q, address):
    key(q, 'ctrl-l')
    codes = {'/':'slash', '.':'dot', ':':'shift-semicolon', '-':'minus',
             ',':'comma', '<':'shift-comma', '>':'shift-dot', '#':'shift-3',
             '(':'shift-9', ')':'shift-0', ';':'semicolon', '{':'shift-bracket_left',
             '}':'shift-bracket_right'}
    for char in address:
        key(q, codes.get(char, char))
    shot(q, 'typed')
    key(q, 'ret')


def machine(memory='512M', kernel=smoke.ROOT/'wyzar', monitor_port=45459, extra_args=()):
    rtc = datetime.datetime.now(datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%S')
    return smoke.Qemu(storage=not smoke.BOOT_ISO, resolution=(1280,800), monitor_port=monitor_port, memory=memory, kernel=kernel,
        extra_args=('-snapshot','-netdev','user,id=net','-device','rtl8139,netdev=net,id=nic0',
                    '-cpu','max','-smp','4','-rtc','base='+rtc)+tuple(extra_args))


def main():
    smoke.IMAGE = Path(sys.argv[sys.argv.index('--image')+1]) if '--image' in sys.argv else smoke.ROOT/'wyzar-usb.img'
    q = machine('1536M')
    try:
        boot(q, '--open' in sys.argv, '--start' in sys.argv)
        if '--start' in sys.argv:print('PASS: Browser opened from the normal Start launcher',flush=True)
        if '--open' in sys.argv:
            key(q, 'ret')
            for _ in range(40):
                time.sleep(1)
                if has_paragraph(shot(q, 'open-link')):
                    print('PASS: shell HTTPS launch and Enter to navigate')
                    return
            raise AssertionError('Shell link did not open')
        key(q,'ctrl-shift-c')
        time.sleep(2.5)
        shot(q,'browser-idle')
        key(q,'ctrl-t')
        key(q,'ctrl-w')
        visit(q,'http://example.org')
        time.sleep(.5)
        error=shot(q,'insecure')
        # Anti-aliased warning text blends into the dark status bar.
        assert warning_pixels(error) > 100, 'Insecure address was not rejected'
        if '--public' in sys.argv:
            visit(q,'example.org')
            for _ in range(40):
                time.sleep(1)
                pixels=shot(q,'public')
                if has_paragraph(pixels):
                    break
            else:
                raise AssertionError('No public page rendered')
            # Include the quiet-page backoff and several CPU samples.
            samples=set()
            for second in (4, 8, 12, 16):
                time.sleep(4)
                frame=shot(q, f'public-idle-{second}')
                samples.add(b''.join(frame[(1280*y+760)*3:(1280*y+929)*3] for y in range(630,652)))
            assert len(samples)>1, 'CPU monitor did not refresh while idle'
            baseline=shot(q,'public-idle')
            key(q,'ctrl-d')
            for shortcut,label in [('ctrl-b','bookmarks'),('ctrl-h','history'),('ctrl-i','requests')]:
                key(q,shortcut)
                time.sleep(.5)
                panel=shot(q,label)
                assert panel.count(bytes.fromhex('efecf6'))>8000, label
                assert body(panel)!=body(baseline), label
                key(q,'esc')
            key(q,'ctrl-t')
            time.sleep(.5)
            key(q,'ctrl-w')
            time.sleep(.5)
            assert has_paragraph(shot(q,'return')), 'Lost page after switching tabs'
        if '--ethernet' in sys.argv:
            # The wired slot sits immediately to the left of the speaker.
            def tray(label):
                pixels = shot(q, 'ethernet-' + label)
                return b''.join(pixels[(1280*y+1115)*3:(1280*y+1146)*3]
                                for y in range(766,794))
            connected = tray('connected')
            try:
                q.command('set_link', {'name':'nic0', 'up':False})
                time.sleep(1.5)
                disconnected = tray('disconnected')
            finally:
                q.command('set_link', {'name':'nic0', 'up':True})
            time.sleep(1.5)
            restored = tray('restored')
            assert connected.count(b'\xee\xee\xee')>25, 'No wired link icon'
            assert disconnected!=connected and restored==connected, 'Wired icon did not follow link state'
            print('PASS: Ethernet icon followed disconnect and reconnect')
        if '--restart' in sys.argv:
            click(q,938,35)
            time.sleep(.7)
            closed=shot(q,'main-browser-closed')
            assert closed.count(bytes.fromhex('faf9fc'))<100000,'Browser window did not close'
            start_browser(q)
            reopened=shot(q,'main-browser-reopened')
            assert reopened.count(bytes.fromhex('faf9fc'))>100000,'Browser did not reopen'
            print('PASS: Browser closed and reopened through the normal desktop',flush=True)
        print('PASS: WebKit browser in isolated USB snapshot')
    finally:
        q.close()


if __name__ == '__main__':
    main()
