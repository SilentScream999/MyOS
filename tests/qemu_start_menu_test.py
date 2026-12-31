#!/usr/bin/env python3
"""After make wyzar settings.elf, test Start and Preferences on a private ISO."""
import io
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import time
import qemu_storage_smoke as smoke

ROOT, OUT = smoke.ROOT, smoke.OUT


def main():
    OUT.mkdir(exist_ok=True)
    symbols = subprocess.check_output(['nm', '-n', str(ROOT/'wyzar')], text=True)
    def address(name):
        return int(next(line.split()[0] for line in symbols.splitlines()
                        if line.split()[-1].endswith(name)), 16)
    # Private boot media leaves the user's persistent USB image untouched.
    with tempfile.TemporaryDirectory(dir=OUT) as directory:
        media = Path(directory)
        (media/'boot').mkdir()
        for name in ('wyzar', 'init.elf'):
            shutil.copyfile(ROOT/('build/'+name if name.endswith('.elf') else name), media/'boot'/name)
        shutil.copyfile(ROOT/'limine.conf', media/'limine.conf')
        shutil.copyfile(ROOT/'limine/limine-uefi-cd.bin', media/'limine-uefi-cd.bin')
        package=OUT/'start-settings-test.wiz'
        subprocess.run(['python3',str(ROOT/'tools/wiz_pack.py'),'pack','--elf',str(ROOT/'build/settings.elf'),
                        '--manifest',str(ROOT/'assets/apps/settings/app.manifest'),'-o',str(package)],
                       check=True,stdout=subprocess.DEVNULL)
        with tarfile.open(ROOT/'initrd.tar') as source, \
             tarfile.open(media/'boot/initrd.tar', 'w', format=tarfile.USTAR_FORMAT) as archive:
            for item in source:
                if item.name.removeprefix('./')!='bin/settings.wiz':
                    archive.addfile(item,source.extractfile(item) if item.isfile() else None)
            archive.add(package, arcname='bin/settings.wiz')
            for index in range(40):
                base = f'apps/menu-test{index:02}'
                for name, data in (
                    ('app.manifest', f'name=Menu Test {index:02}\nexec=/{base}/main.elf\n'.encode()),
                    ('main.elf', (ROOT/'build/win_test.elf').read_bytes())):
                    info = tarfile.TarInfo(base+'/'+name)
                    info.size = len(data)
                    archive.addfile(info, io.BytesIO(data))
        smoke.ISO_PATH = OUT/'start-menu-test.iso'
        subprocess.run(['xorriso', '-as', 'mkisofs', '--efi-boot', 'limine-uefi-cd.bin',
                        '-efi-boot-part', '--efi-boot-image', '--protective-msdos-label',
                        str(media), '-o', str(smoke.ISO_PATH)], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    smoke.BOOT_ISO = True
    for width, height in ((1024, 768), (800, 600)):
        q = smoke.Qemu(storage=False, resolution=(width, height))
        def scalar(name, size=4, signed=False):
            path = OUT/'start-menu-memory.bin'
            q.command('stop')
            try:
                assert not q.monitor(f'memsave 0x{address(name):x} {size} "{path}"')
                return int.from_bytes(path.read_bytes(), 'little', signed=signed)
            finally:
                q.command('cont')
        def move(x, y):
            for _ in range(80):
                dx, dy = x-scalar('g_mouse_x', signed=True), y-scalar('g_mouse_y', signed=True)
                if abs(dx)<=2 and abs(dy)<=2:
                    break
                q.monitor(f'mouse_move {max(-80,min(80,dx))} {max(-80,min(80,dy))}')
                time.sleep(.025)
            else:
                raise AssertionError('Pointer did not reach target')
        def click(x, y):
            move(x, y)
            q.monitor('mouse_button 1'); time.sleep(.08)
            q.monitor('mouse_button 0'); time.sleep(.2)
        def key(name):
            assert not q.monitor(f'sendkey {name} 60')
            time.sleep(.4)
        try:
            for _ in range(60):
                time.sleep(1)
                try:
                    log = q.capture('start-menu-boot')
                except AssertionError:
                    continue
                if '[init] Decoupled terminal boot.' in log:
                    break
            else:
                raise AssertionError('Boot failed')
            mouse = next(m for m in q.command('query-mice') if 'USB' in m['name'] or 'HID' in m['name'])
            q.monitor(f"mouse_set {mouse['index']}")
            bar = scalar('g_taskbar_h')
            assert scalar('g_start_style',1) == 0
            def start_pixels(state):
                path=OUT/f'start-button-{state}-{height}.ppm'
                q.command('screendump', {'filename': str(path)})
                return path.read_bytes().split(b'\n',3)[3]

            def pixel(pixels, x, y):
                offset=(y*width+x)*3
                return pixels[offset:offset+3]

            button_top=height-bar+5
            move(140,height-bar//2)
            assert pixel(start_pixels('idle'),14,button_top)==bytes((0x1a,0x3a,0x90))
            move(45,height-bar//2)
            time.sleep(.2)
            assert pixel(start_pixels('hover'),14,button_top)==bytes((0x1a,0x3a,0x90))
            click(45, height-bar//2)
            time.sleep(2)
            assert scalar('g_menu_open', 1)
            move(140,height-bar//2)
            time.sleep(.2)
            opened=start_pixels('open')
            assert pixel(opened,14,button_top)==bytes((0x1a,0x3a,0x90))
            button_right=6+max(80,height*138//1080)
            # The open face has no accent stripe across its lower rows.
            face=opened[((height-8)*width+7)*3:((height-8)*width+button_right-1)*3]
            assert face == face[:3]*(len(face)//3)
            # Isolate the near-white label from the lavender logo and check its ink bounds.
            text_columns=[]
            for y in range(button_top+1,height-6):
                for x in range(7,button_right-1):
                    r,g,b=pixel(opened,x,y)
                    if r>=220 and g>=224 and b>=245:
                        text_columns.append(x)
            shift=max(5,height*10//1080)
            assert text_columns and abs(min(text_columns)+max(text_columns)+1-(6+button_right+2*shift))<=6
            scale=max(48,min(100,(width-16)*100//560,(height-bar-16)*100//486))
            px=lambda n:(n*scale+50)//100
            panel_width,panel_height=px(560),px(486)
            top=height-bar-panel_height-8;left=8;row=px(44)
            rows=(panel_height-px(106)-px(59)-px(12))//row
            assert scalar('g_menu_first') == 0
            power_right=left+panel_width-px(18)
            power_y=top+panel_height-px(30)
            q.capture(f'start-footer-{height}')
            click(power_right-40,power_y)
            assert scalar('g_menu_power_open',1) and not scalar('g_sleep_available',1)
            power_row=max(32,height*40//1080)
            flyout_top=top+panel_height-px(59)+px(10)-5-3*power_row-12
            q.capture(f'start-power-{height}')
            click(power_right-55,flyout_top+6+power_row//2)  # Unavailable Sleep row
            assert scalar('g_menu_power_open',1) and scalar('g_menu_open',1)
            key('esc'); assert not scalar('g_menu_power_open',1) and scalar('g_menu_open',1)
            key('esc')  # Return keyboard focus to search.
            for _ in range(6):
                if scalar('g_menu_footer_focus',signed=True)==-7:break
                key('tab')
            assert scalar('g_menu_footer_focus',signed=True)==-7;key('ret')
            assert scalar('g_menu_power_open',1) and scalar('g_menu_power_selected')==1
            key('down'); assert scalar('g_menu_power_selected')==2
            key('down'); assert scalar('g_menu_power_selected')==1  # Skip Sleep
            key('esc'); key('esc')
            assert scalar('g_menu_open',1)
            # Verify actual display pixels while the empty field idles.
            screenshot=OUT/f'start-menu-caret-{height}.ppm'
            caret_x=left+px(18)+px(40)
            caret_y=top+px(16)+px(42)//2
            start=(caret_y*width+caret_x)*3
            def caret_pixels():
                q.command('screendump', {'filename': str(screenshot)})
                magic, size, depth, pixels=screenshot.read_bytes().split(b'\n',3)
                assert (magic, size, depth)==(b'P6',f'{width} {height}'.encode(),b'255')
                return pixels[start:start+6]

            def wait_for_caret(color):
                deadline=time.monotonic()+3
                while time.monotonic()<deadline:
                    if caret_pixels()==bytes(color)*2:
                        return
                    time.sleep(.06)
                raise AssertionError(f'Caret did not render phase {color}')

            wait_for_caret((0xb9,0xc5,0xee))
            wait_for_caret((0x22,0x2b,0x3d))
            wait_for_caret((0xb9,0xc5,0xee))
            click(left+panel_width-px(72),top+px(85))
            assert scalar('g_menu_all_apps',1)
            click(left+panel_width-px(148),top+px(85))
            assert scalar('g_menu_first') == rows
            q.monitor('mouse_move 0 0 1'); time.sleep(.4)
            assert scalar('g_menu_first') != rows
            key('home'); assert scalar('g_menu_first') == 0
            key('pgdn'); assert scalar('g_menu_first') == rows
            key('pgup'); assert scalar('g_menu_first') == 0
            # First catalog page contains 40 fixture registrations. The second
            # page must launch the actual corresponding app, beyond index 16.
            q.type('menu test',pause=.2)
            assert scalar('g_menu_matches')==40
            key('pgdn'); key('pgdn')
            assert scalar('g_menu_first') == rows*2
            before = scalar('g_window_count')
            click(left+px(80),top+px(106)+row//2)
            for _ in range(30):
                if scalar('g_window_count') >= before+1:
                    break
                time.sleep(.2)
            log=q.capture(f'start-menu-launch-{height}')
            # Plain ELF launches may also acquire a separate console window.
            assert scalar('g_window_count') >= before+1, log[-6000:]
            assert not scalar('g_menu_open', 1)
            click(45, height-bar//2); assert scalar('g_menu_first') == 0
            click(left+panel_width-px(72),top+px(85))
            key('end'); assert scalar('g_menu_first') >= 40-rows
            q.capture(f'start-menu-end-{height}')
            q.type('menu test', pause=.2)
            assert scalar('g_menu_matches') == 40 and scalar('g_menu_first') == 0
            key('pgdn'); assert scalar('g_menu_first') == rows
            q.type(' 3', pause=.2)
            assert scalar('g_menu_matches') == 10 and scalar('g_menu_first') == 0
            key('9'); assert scalar('g_menu_matches') == 1
            key('x')
            assert scalar('g_menu_matches') == 0 and scalar('g_menu_first') == 0
            key('ret'); assert scalar('g_menu_open', 1)
            key('backspace'); assert scalar('g_menu_matches') == 1
            q.capture(f'start-menu-search-{height}')
            before = scalar('g_window_count')
            key('ret'); assert not scalar('g_menu_open', 1)
            for _ in range(30):
                if scalar('g_window_count') > before:
                    break
                time.sleep(.2)
            assert scalar('g_window_count') > before
            click(45, height-bar//2)
            assert scalar('g_menu_query', 1) == 0
            q.type('menu-test39', pause=.2)
            assert scalar('g_menu_matches') == 1
            key('esc'); assert scalar('g_menu_open', 1) and scalar('g_menu_query', 1) == 0
            key('esc'); assert not scalar('g_menu_open', 1)
            move(140,height-bar//2)
            time.sleep(.2)
            assert pixel(start_pixels('closed'),14,button_top)==bytes((0x1a,0x3a,0x90))
            print(f'Start menu QEMU {width}x{height}: button states, navigation, live search, and launch passed', flush=True)
            if height==768:
                click(45,height-bar//2)
                before=scalar('g_window_count')
                click(66,power_y)  # Settings shortcut
                time.sleep(1)
                assert not scalar('g_menu_open',1) and scalar('g_window_count')>before
                settings_window=scalar('g_focused_win_id')
                click(188,260)  # Settings > Start
                q.capture('start-style-preferences')
                click(650,280)  # Muted + START
                assert scalar('g_start_style',1)==1 and scalar('g_sb_w')==button_right-6
                assert pixel(start_pixels('muted'),14,button_top)==bytes((0x4b,0x58,0x80))
                click(860,280)  # Icon only
                assert scalar('g_start_style',1)==2 and scalar('g_sb_w')==bar-10
                click(20,height-bar//2)
                assert scalar('g_menu_open',1)
                key('esc')
                click(440,280)  # Blue + START
                assert scalar('g_start_style',1)==0 and scalar('g_sb_w')==button_right-6
                assert pixel(start_pixels('blue-restored'),14,button_top)==bytes((0x1a,0x3a,0x90))
                before=scalar('g_window_count')
                click(45,height-bar//2)
                for _ in range(6):
                    if scalar('g_menu_footer_focus',signed=True)==-9:break
                    key('tab')
                assert scalar('g_menu_footer_focus',signed=True)==-9;key('ret')
                assert not scalar('g_menu_open',1) and scalar('g_window_count')==before
                assert scalar('g_focused_win_id')==settings_window
                print('Settings > Start switched all three styles live, including the compact hit area',flush=True)
        finally:
            q.close()


if __name__ == '__main__':
    main()
