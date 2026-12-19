"""Boot an isolated snapshot. --public contacts example.org and www.w3.org."""
import datetime
import sys
import subprocess
import time
import qemu_storage_smoke as smoke
from run_explorer_tests import save_png

OUT = smoke.OUT / 'browser'


def shot(q, name):
    label = 'browser/' + name
    log = q.capture(label)
    save_png(OUT / (name + '.ppm'), OUT / (name + '.png'))
    assert 'PANIC' not in log, log[-600:]
    return (OUT / (name + '.ppm')).read_bytes().split(b'\n', 3)[3]


def key(q, code):
    assert not q.monitor('sendkey ' + code + ' 50')
    time.sleep(.16)


def has_paragraph(pixels):
    # Count ink in the document, including partially covered FreeType pixels.
    # Ignore chrome and the centered loading indicator.
    ink = sum(1 for y in range(153,275) for x in range(155,875)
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
        path = OUT/'pointer'
        assert not q.monitor(f'memsave 0x{symbols["g_mouse_"+axis]:x} 4 "{path}"')
        return int.from_bytes(path.read_bytes(), 'little')
    for _ in range(70):
        dx,dy = x-coord('x'), y-coord('y')
        if abs(dx)<=2 and abs(dy)<=2:
            break
        q.monitor(f'mouse_move {max(-70,min(dx,70))} {max(-70,min(dy,70))}')
        time.sleep(.04)
    else:
        raise AssertionError('Mouse did not reach browser')


def click(q, x, y):
    move_pointer(q, x, y)
    q.monitor('mouse_button 1')
    time.sleep(.1)
    q.monitor('mouse_button 0')
    time.sleep(.2)


def boot(q):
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
    q.type('run /bin/browser.wiz\n', pause=2)
    pixels = shot(q, 'start')
    assert pixels.count(bytes.fromhex('faf9fc')) > 100000, 'Browser did not open'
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


def machine(memory='512M', kernel=smoke.ROOT/'wyzar', monitor_port=45459):
    rtc = datetime.datetime.now(datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%S')
    return smoke.Qemu(storage=not smoke.BOOT_ISO, resolution=(1280,800), monitor_port=monitor_port, memory=memory, kernel=kernel,
        extra_args=('-snapshot','-netdev','user,id=net','-device','rtl8139,netdev=net',
                    '-cpu','max','-smp','4','-rtc','base='+rtc))


def main():
    smoke.IMAGE = OUT / 'wyzar-browser.img'
    q = machine()
    try:
        boot(q)
        click(q,471,496)
        for _ in range(16):
            time.sleep(.5)
            lab=shot(q,'lab')
            # Only the JS-created number sequence and appended paragraph
            # use these colors. The static fallback cannot satisfy this.
            if lab.count(bytes.fromhex('007566'))>40 and lab.count(bytes.fromhex('6141aa'))>30:
                break
        else:
            raise AssertionError('Content process, DOM, CSS or JavaScript failed')
        print('PASS: restricted child rendered both scripted DOM updates', flush=True)
        click(q, 220, 426)
        for _ in range(20):
            time.sleep(.25)
            result = shot(q, 'lab-event')
            # Only the timer sets this color. Check the newly added digits
            # beyond the original run as well, which require the Promise job.
            extension = b''.join(result[(1280*y+444)*3:(1280*y+500)*3] for y in range(378,410))
            if extension.count(bytes.fromhex('1a6596')) > 8:
                break
        else:
            raise AssertionError('Click, Promise or timer did not update the existing document')
        key(q, 'ctrl-t')
        key(q, 'ctrl-w')
        time.sleep(.3)
        if shot(q, 'lab-resume').count(bytes.fromhex('1a6596')) < 40:
            raise AssertionError('Switching tabs lost the live document')
        click(q, 220, 426)
        for _ in range(20):
            time.sleep(.25)
            again = shot(q, 'lab-repeat')
            extension = b''.join(again[(1280*y+506)*3:(1280*y+580)*3] for y in range(378,410))
            if extension.count(bytes.fromhex('1a6596')) > 8:
                break
        else:
            raise AssertionError('Returning to the tab lost the content process')
        print('PASS: live click, Promise, timer repaint and interaction after tab switch', flush=True)
        # A script that never returns must yield a static copy of its
        # original document. Confirm the next navigation can run JS again.
        visit(q, 'data:text/html,<style>h1{color:#087957}</style><h1>recovered</h1><script>while(1);</script>')
        for _ in range(24):
            time.sleep(.5)
            if shot(q, 'recovered').count(bytes.fromhex('087957')) > 35:
                break
        else:
            raise AssertionError('Missing readable page after runaway script')
        visit(q, 'about:lab')
        for _ in range(16):
            time.sleep(.5)
            if shot(q, 'restarted').count(bytes.fromhex('6141aa')) > 30:
                break
        else:
            raise AssertionError('Cannot execute scripts after recovery')
        print('PASS: static recovery and fresh scripted navigation', flush=True)
        if '--public' in sys.argv:
            visit(q, 'example.org')
            for _ in range(20):
                time.sleep(1)
                pixels = shot(q, 'public')
                if has_paragraph(pixels):
                    break
            else:
                raise AssertionError('No public page rendered')
            key(q, 'ctrl-t')
            time.sleep(.4)
            click(q, 471, 399)
            for _ in range(20):
                time.sleep(1)
                pixels = shot(q, 'web')
                if pixels.count(bytes.fromhex('c3b9ed')) > 150:
                    break
            else:
                raise AssertionError('No links on the second page')
            click(q,480,220)
            for _ in range(20):
                time.sleep(1)
                linked = shot(q,'linked')
                if linked.count(bytes.fromhex('c3b9ed')) > 20 and linked[110*1280*3:122*1280*3]!=pixels[110*1280*3:122*1280*3]:
                    break
            else:
                raise AssertionError('Relative link did not navigate')
            key(q,'alt-left')
            for _ in range(20):
                time.sleep(1)
                if body(shot(q,'back')) == body(pixels):
                    break
            else:
                raise AssertionError('Back navigation failed')
            key(q,'spc')
            time.sleep(.6)
            assert body(pixels) != body(shot(q,'scroll'))
            key(q,'ctrl-w')
            time.sleep(.6)
            assert has_paragraph(shot(q,'return'))
            visit(q,'http://example.org')
            time.sleep(.5)
            error = shot(q,'insecure')
            # Anti-aliased warning text blends into the dark status bar.
            warning = sum(1 for y in range(632,650) for x in range(78,410)
                          for i in [(1280*y+x)*3]
                          if error[i] > 200 and error[i] > error[i+1]+35
                          and error[i+1] > error[i+2])
            assert warning > 100, 'Insecure address was not rejected'
            key(q,'esc')
            key(q,'ctrl-t')
            key(q,'tab')
            key(q,'tab')
            key(q,'ret')
            for _ in range(20):
                time.sleep(1)
                if body(shot(q,'keyboard')) == body(pixels):
                    break
            else:
                raise AssertionError('Keyboard activation failed')
        print('PASS: native browser in isolated USB snapshot')
    finally:
        q.close()


if __name__ == '__main__':
    main()
