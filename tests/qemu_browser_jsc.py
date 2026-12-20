"""Boot the trusted interpreter fixture as the initial task on a disposable ISO."""
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import time

import qemu_storage_smoke as smoke
from qemu_browser_runtime import layout, symbols, OUT, ROOT


def read_frame(read, cr3, address, size):
    """Read a page-aligned guest surface through the task's page tables."""
    base = 0xffff800000000000
    mask = 0x000ffffffffff000
    cache = {}
    runs = []
    assert not address % 4096 and size > 0
    for page in range(address, address + size, 4096):
        table = cr3
        for shift in (39, 30, 21, 12):
            if table not in cache:
                cache[table] = struct.unpack('<512Q', read(base + table, 4096))
            entry = cache[table][(page >> shift) & 511]
            assert entry & 1 and (shift == 12 or not entry & 128)
            table = entry & mask
        if runs and runs[-1][0] + runs[-1][1] == table:
            runs[-1][1] += 4096
        else:
            runs.append([table, 4096])
    return b''.join(read(base + start, length) for start, length in runs)[:size]


def save_frame(data, name):
    from run_explorer_tests import save_png
    assert len(data) == 1200 * 800 * 4
    rgb = bytearray(1200 * 800 * 3)
    rgb[0::3], rgb[1::3], rgb[2::3] = data[2::4], data[1::4], data[0::4]
    assert data.count(bytes.fromhex('5079ffff')) > 800
    assert data.count(bytes.fromhex('3d3c13ff')) > 100
    # A painted illustration alone cannot satisfy the page check. Look for
    # dark glyphs in the headline, three article columns and both footers.
    for left, top, width, height in [(55, 185, 385, 155), (55, 553, 340, 110),
                                     (440, 553, 320, 110), (805, 553, 330, 110),
                                     (50, 685, 225, 70), (925, 685, 225, 70)]:
        dark = sum(rgb[3*(1200*y+x)+1] < 165 for y in range(top, top+height)
                   for x in range(left, left+width))
        assert dark > 50, (left, top, dark)
    with tempfile.TemporaryDirectory() as directory:
        ppm = Path(directory) / 'frame.ppm'
        ppm.write_bytes(b'P6\n1200 800\n255\n' + rgb)
        save_png(ppm, OUT / name)
    return rgb


def check_window(q, directory, rgb):
    from run_explorer_tests import save_png
    # Compare full scanlines from both SVGs, captions and footer to the
    # composed desktop. Allow for the cursor and asynchronous window flips.
    window = Path(directory) / 'desktop.ppm'
    for _ in range(12):
        time.sleep(.2)
        q.command('screendump', {'filename': str(window)})
        _, dimensions, _, desktop = window.read_bytes().split(b'\n', 3)
        width, height = map(int, dimensions.split())
        x, y = 96, 50 + 84
        assert x + 1200 <= width and y + 800 <= height
        matches = 0
        for row in range(0, 800, 8):
            start = 3 * ((y + row) * width + x)
            matches += desktop[start:start + 3600] == rgb[row * 3600:(row + 1) * 3600]
        if matches >= 90:
            save_png(window, OUT / 'tideline-window.png')
            return
    raise AssertionError(f'WebCore desktop scanlines matched {matches}/100')


def main(build, sandbox=False, webcore=False, document=False, preview=False, process=False):
    OUT.mkdir(parents=True, exist_ok=True)
    kernel = symbols(ROOT / 'wyzar')
    fixture = build / ('document.elf' if document else 'sandbox.elf' if sandbox else 'probe.elf')
    if process:
        fixture = build / 'process.elf'
        listing = subprocess.check_output(['nm', '-C', fixture], text=True)
        for symbol in ('WebKit::WebProcess::initializeWebProcess(', 'WebKit::WebProcess::createWebPage(',
                       'WebKit::WebPage::loadRequest(', 'WebKit::SoftwareDrawingArea::',
                       'WebKit::WebProcess::didReceiveMessage('):
            if symbol not in listing:
                raise AssertionError(f'Missing upstream process component: {symbol}')
    if sum((sandbox, webcore, document, preview, process)) > 1:
        raise ValueError('Select only one guest fixture')
    if preview:
        fixture = build / 'preview.elf'
        listing = subprocess.check_output(['nm', '-C', fixture], text=True)
        for symbol in ('WebCore::HTMLTokenizer::', 'WebCore::CSSTokenizer::',
                       'WebCore::SVGPathParser::parse(', 'WebCore::FontPlatformData::',
                       'hb_shape', 'FT_New_Memory_Face', 'cairo_show_glyphs'):
            if symbol not in listing:
                raise AssertionError(f'Missing guest preview component: {symbol}')
    if document:
        listing = subprocess.check_output(['nm', '-C', fixture], text=True)
        for symbol in ('wyzar_render_document', 'WebCore::DocumentWriter::begin(',
                       'WebCore::Document::updateLayoutIgnorePendingStylesheets(',
                       'WebCore::ScrollView::paint(', 'WebCore::LocalFrameView::paintContents('):
            if symbol not in listing:
                raise AssertionError(f'Missing document code in guest fixture: {symbol}')
    if webcore:
        listing = subprocess.check_output(['nm', '-C', fixture], text=True)
        for symbol in ('PAL::TextCodecUTF8::decode(', 'WebCore::HTMLTokenizer::', 'WebCore::CSSTokenizer::',
                       'WebCore::Layout::BoxGeometry::', 'WebCore::SVGPathParser::parse(',
                       'WebCore::PathCairo::platformPath(',
                       'WebCore::copyRectFromOneSurfaceToAnother(', 'IPC::Decoder::create(', 'IPC::Encoder::Encoder(',
                       'WTF::RunLoop::cycle(', 'WTF::RunLoop::dispatchAfter(', 'wpe_keyval_to_unicode'):
            if symbol not in listing:
                raise AssertionError(f'Missing upstream code in guest fixture: {symbol}')
    companion = build / 'child.elf' if webcore else ROOT / 'build/browser/jsc/source-content.elf'
    for elf in ((fixture,) if document or preview or process else (fixture, companion)):
        undefined = subprocess.check_output(['nm', '-u', elf], text=True)
        headers = subprocess.check_output(['readelf', '-lW', elf], text=True, stderr=subprocess.PIPE)
        # Clang emits an optional TLS initializer for a zero-initialized
        # counter. There is no dynamic loader and this weak reference is null.
        if (document or process) and undefined.split() == ["w", "_ZTHN7WebCore21ScriptDisallowedScope7s_countE"]:
            undefined = ""
        if undefined.strip() or re.search(r'^\s*(INTERP|DYNAMIC)\s', headers, re.M):
            raise AssertionError(f'Unexpected external dependencies in {elf}')
        names = symbols(elf)
        expected = not sandbox if elf == fixture else not webcore
        if ('JSEvaluateScript' in names) != expected or 'JS_Eval' in names:
            raise AssertionError(f'Wrong script engine in {elf}')
        if elf == fixture:
            address = names['jsc_probe']
    assert address % 4096 == 0
    cr3_at, next_at, _ = layout()
    with tempfile.TemporaryDirectory() as directory:
        stage = Path(directory) / 'iso'
        boot = stage / 'boot'
        boot.mkdir(parents=True)
        shutil.copyfile(ROOT / 'wyzar', boot / 'wyzar')
        probe = fixture if sandbox else fixture.with_suffix('.stripped')
        # Full WebCore exceeds the regular 32 MiB application limit. Only
        # this disposable ISO uses the kernel's existing Limine init module
        # fallback, with the normal console host still in the ramdisk.
        assert 0 < probe.stat().st_size <= (128 if document or process else 32) * 1024 * 1024
        shutil.copyfile(probe if document or process else ROOT / 'build/init.elf', boot / 'init.elf')
        replaced = False
        with tarfile.open(ROOT / 'initrd.tar') as src, tarfile.open(boot / 'initrd.tar', 'w',
                                                                   format=tarfile.USTAR_FORMAT) as dst:
            if sandbox:
                dst.add(ROOT / 'build/browser/jsc/source-content.elf', arcname='share/system/webcontent.wiz')
            if webcore:
                child = build / 'child.stripped'
                info = tarfile.TarInfo('./share/system/webcore-test.wiz')
                info.size = child.stat().st_size
                assert 0 < info.size <= 32 * 1024 * 1024
                info.mode = 0o755
                with child.open('rb') as data:
                    dst.addfile(info, data)
            for item in src:
                if item.name.lstrip('./') == 'share/system/webcore-page.elf':
                    continue
                if item.name.lstrip('./') == 'bin/init.elf':
                    assert not replaced and item.isfile()
                    if document or process:
                        replaced = True
                        continue
                    item.size = probe.stat().st_size
                    with probe.open('rb') as data:
                        dst.addfile(item, data)
                    replaced = True
                else:
                    dst.addfile(item, src.extractfile(item) if item.isfile() else None)
        assert replaced
        shutil.copyfile(ROOT / 'limine.conf', stage / 'limine.conf')
        shutil.copyfile(ROOT / 'limine/limine-uefi-cd.bin', stage / 'limine-uefi-cd.bin')
        smoke.ISO_PATH = Path(directory) / 'jsc.iso'
        smoke.BOOT_ISO = True
        subprocess.run(['xorriso', '-as', 'mkisofs', '--efi-boot', 'limine-uefi-cd.bin',
                        '-efi-boot-part', '--efi-boot-image', '--protective-msdos-label', str(stage),
                        '-o', str(smoke.ISO_PATH)], check=True, stderr=subprocess.DEVNULL)
        q = smoke.Qemu(storage=False, monitor_port=45468, resolution=(1600,1050) if document else (1280,800),
                       extra_args=('-cpu','max','-smp','2','-snapshot','-nic','none'))
        q.sock.settimeout(15)
        def read(addr, size=8):
            path = Path(directory) / 'memory'
            error = q.monitor(f'memsave 0x{addr:x} {size} "{path}"')
            if error:
                raise ValueError(error)
            return path.read_bytes()
        def number(addr, size=8):
            return int.from_bytes(read(addr,size),'little')
        try:
            deadline = time.monotonic() + 75
            while time.monotonic() < deadline:
                time.sleep(.25)
                try:
                    pid = number(kernel['g_terminal_shell_pid'],4)
                except ValueError:
                    continue
                if pid:
                    break
            else:
                raise AssertionError('Initial task never started')
            task = number(kernel['g_task_list'])
            for _ in range(100):
                if number(task,4) == pid:
                    break
                task = number(task+next_at)
            else:
                raise AssertionError('Initial task disappeared')
            base = 0xffff800000000000
            cr3 = table = number(task+cr3_at)&~4095
            for shift in (39,30,21,12):
                entry = number(base+table+((address>>shift)&511)*8)
                assert entry&1
                table = entry&0x000ffffffffff000
            old = None
            for _ in range(280):
                state = struct.unpack('<5Q', read(base+table, 40))
                if state != old:
                    print('JSC probe',*(hex(x) for x in state))
                    old = state
                if state[0] == 1:
                    if sandbox:
                        assert state[2] == 130 and state[3] and state[4] == 1
                        print('PASS: packaged JSC child, IPC, runaway script termination, memory limit and recovery')
                        return
                    assert state[2:5] == (50, 84, 1)
                    if process:
                        print('PASS: WebProcess initialization, main thread ping, worker registration scope, WebPage creation, HTML paint, script title and JavaScriptCore')
                        return
                    if preview:
                        assert 'preview_frame' in names
                        save_frame(read_frame(read, cr3, names['preview_frame'], 1200*800*4), 'tideline-guest.png')
                        print('PASS: native Wyzar component preview saved to', OUT / 'tideline-guest.png')
                        return
                    if document:
                        pixels = read_frame(read, cr3, names['document_frame'], 1200*800*4)
                        check_window(q, directory, save_frame(pixels, 'tideline-document.png'))
                        print('PASS: Wyzar WebCore document, layout, clipboard, AX, digest and Browser window')
                        return
                    if webcore:
                        print('PASS: native JSC, WTF run loop, PAL UTF-8, Tideline HTML/CSS tokens, SVG paths, '
                              'box geometry, Cairo wave pixels, restricted child IPC round trip and WPE key mapping')
                        return
                    print('PASS: Wyzar JavaScriptCore arithmetic, Promise, full GC, Intl, Unicode, exceptions, DOM click, timer, VM release and worker join')
                    return
                if state[0] > 100:
                    break
                time.sleep(.1)
            raise AssertionError(f'Interpreter stopped at {old}')
        except Exception:
            print(q.capture('browser/jsc')[-600:])
            raise
        finally:
            q.close()


if __name__ == '__main__':
    main(Path(sys.argv[1]), '--sandbox' in sys.argv, '--webcore' in sys.argv,
         '--document' in sys.argv, '--preview' in sys.argv, '--process' in sys.argv)
