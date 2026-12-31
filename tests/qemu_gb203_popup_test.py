#!/usr/bin/env python3
"""Check Start hover and popup dismissal in a temporary QEMU disk overlay.

Run from the project root with the matching unstripped wyzar kernel.
This tests the shared shell renderer. GPU dispatch uses the GR mock.
"""
import argparse
import subprocess
import time
from pathlib import Path
import qemu_storage_smoke as smoke

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    args = parser.parse_args()
    smoke.IMAGE = args.image.resolve(strict=True)
    smoke.OUT = smoke.OUT / 'gb203-popup'
    smoke.OUT.mkdir(parents=True, exist_ok=True)
    smoke.BOOT_ISO = False
    symbols = subprocess.check_output(['nm', '-n', '-C', 'wyzar'], text=True).splitlines()

    def address(name):
        return next((int(line.split()[0], 16) for line in symbols if line.split()[-1] == name))
    q = smoke.Qemu(memory='1536M', resolution=(1280, 800), monitor_port=45968, extra_args=('-snapshot',))

    def scalar(name, size=4):
        path = smoke.OUT / 'state.bin'
        q.command('stop')
        try:
            assert not q.monitor(f'memsave 0x{address(name):x} {size} "{path}"')
            return int.from_bytes(path.read_bytes(), 'little')
        finally:
            q.command('cont')

    def move(x, y):
        for _ in range(80):
            dx = x - scalar('g_mouse_x')
            dy = y - scalar('g_mouse_y')
            if abs(dx) <= 1 and abs(dy) <= 1:
                return
            q.monitor(f'mouse_move {max(-80, min(80, dx))} {max(-80, min(80, dy))}')
            time.sleep(0.02)
        raise AssertionError('Pointer did not move')

    def click(x, y):
        move(x, y)
        q.monitor('mouse_button 1')
        time.sleep(0.08)
        q.monitor('mouse_button 0')
        time.sleep(0.2)

    def key(code, duration=60):
        q.command('send-key', {'keys': [{'type': 'qcode', 'data': code}], 'hold-time': duration})
        time.sleep(duration / 1000 + 0.2)
    try:
        log = ''
        for i in range(80):
            time.sleep(1)
            try:
                log = q.capture('boot')
            except AssertionError:
                continue
            if 'Disk shell ready' in log:
                break
        else:
            raise AssertionError(log[-450:])
        time.sleep(2)
        tb = scalar('g_taskbar_h')

        def screenshot(name):
            path = smoke.OUT / (name + '.ppm')
            q.command('screendump', {'filename': str(path)})
            return path.read_bytes().split(b'\n', 3)[3][1280 * 3 * 100:1280 * 3 * (800 - tb - 5)]

        def check(name, field, size, before):
            time.sleep(0.45)
            assert scalar(field, size), name
            visible = screenshot(name)
            if name == 'Start':

                # Check the actual pinned-grid card pixels; cache repair
                # must alter only the hovered card, away from search caret.
                top=800-tb-486-8;left=8+18;card_w=(560-36-21)//4;gap=7
                def cards(buf):
                    out=[]
                    for idx in range(12):
                        x=left+idx%4*(card_w+gap);y=top+106+idx//4*76
                        out.append(b''.join(buf[3*((row-100)*1280+x):3*((row-100)*1280+x+card_w)]
                                            for row in range(y,y+70)))
                    return out
                base=cards(visible)
                for idx in (0,1,5,0):
                    x=left+idx%4*(card_w+gap)+card_w//2
                    move(x,top+106+idx//4*76+34);time.sleep(.34)
                    current=cards(screenshot('hover-'+str(idx)))
                    changed=[j for j in range(12) if current[j]!=base[j]]
                    print('Start hover',idx,'changed cards',changed,flush=True)
                    assert changed==[idx]
                move(42,800-tb//2);time.sleep(.65)
                assert cards(screenshot('hover-restored'))==base
            key('esc')
            time.sleep(0.4)
            assert not scalar(field, size), name
            after = screenshot(name + '-closed')
            assert len(after) == len(before) == len(visible)
            change = sum((a != b for a, b in zip(visible, before)))
            left = sum((a != b for a, b in zip(after, before)))
            time.sleep(0.38)
            later = screenshot(name + '-later')
            # Rainbow can keep moving. Look for popup colors unchanged in both later samples.
            stale = sum((before[i:i + 3] != after[i:i + 3] and after[i:i + 3] == visible[i:i + 3] == later[i:i + 3] for i in range(0, len(after), 3)))
            print(name, change, left, 'persistent popup pixels', stale, flush=True)
            assert change > 10000 and stale < 25
        move(42, 800 - tb // 2)
        time.sleep(0.4)
        before = screenshot('start-before')
        click(42, 800 - tb // 2)
        check('Start', 'g_menu_open', 1, before)
        before = screenshot('clipboard-before')
        q.monitor('sendkey meta_l-v 100')
        check('Clipboard', 'g_clipboard_open', 1, before)
        for x in range(1260, 940, -12):
            move(x, 800 - tb // 2)
            before = screenshot('volume-before')
            click(x, 800 - tb // 2)
            if scalar('g_taskbar_popup') == 6:
                break
        else:
            raise AssertionError('Volume')
        check('Quick Settings', 'g_taskbar_popup', 4, before)
    finally:
        q.close()
if __name__ == '__main__':
    main()
