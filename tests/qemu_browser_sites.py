"""Capture public pages in storage-free guests. Review the PNGs manually."""
from pathlib import Path
import argparse
import socket
import tempfile
import time

import qemu_browser_test as browser
from qemu_browser_session import build


SITES = {
    'google': 'www.google.com/search?q=linux',
    'google-home': 'www.google.com/',
    'google-form': 'www.google.com/',
    'wikipedia': 'en.wikipedia.org/wiki/Linux',
    'github': 'github.com',
    'github-repo': 'github.com/torvalds/linux',
    'reddit': 'www.reddit.com',
    'fast': 'fast.com',
}


def visible_text(pixels):
    # Uniform dark frames and solid headers can satisfy the ink threshold.
    # Require repeated horizontal contrast changes on several scan lines.
    if not browser.has_paragraph(pixels):
        return False
    lines = 0
    for y in range(153, 495, 3):
        row = pixels[(1280*y+155)*3:(1280*y+875)*3:3]
        if sum(abs(a-b) > 50 for a,b in zip(row, row[1:])) >= 16:
            lines += 1
            if lines >= 5:
                return True
    return False


def check_worker(log, address):
    if '[page] Isolated' in log or '[page] worker exit' in log:
        raise AssertionError(f'Page worker stopped at {address}\n{log[-450:]}')


def capture(worker, sites, settle_seconds=30, cpu=False, exercise=False, compare_scripts=False):
    codes = {'/': 'slash', '.': 'dot', '?': 'shift-slash', '=': 'equal'}
    with tempfile.TemporaryDirectory() as directory:
        build(Path(directory), worker, public=True)
        failures = []
        for name in sites:
            address = SITES[name]

            def snapshot(label):
                pixels = browser.shot(q, label, lambda log: check_worker(log, address))
                # The guest log is bounded and can lose an early worker exit.
                # Check the error-coloured status text as well.
                if browser.warning_pixels(pixels) > 100:
                    raise AssertionError(f'Browser displayed an error in {label}.png')
                return pixels

            # Keep independent test guests from connecting to each other's monitor.
            with socket.socket() as listener:
                listener.bind(('127.0.0.1', 0))
                port = listener.getsockname()[1]
            q = browser.machine('1536M', browser.OUT / 'wyzar-webcore', monitor_port=port)
            try:
                browser.boot(q)
                if cpu:
                    browser.key(q, 'ctrl-shift-c')
                    time.sleep(2.5)
                    browser.shot(q, f'webcore-{name}-idle')
                browser.key(q, 'ctrl-l')
                for c in ('?linux' if name == 'google' else address):
                    browser.key(q, 'shift-' + c.lower() if c.isupper() else codes.get(c, c))
                browser.shot(q, 'webcore-' + name + '-typed')
                browser.key(q, 'ret')
                submitted = time.monotonic()
                visible = False
                def measure(pixels):
                    nonlocal visible
                    if cpu and not visible and visible_text(pixels):
                        visible = True
                        print(f'{name} visible content by {time.monotonic()-submitted:.2f}s', flush=True)

                if cpu:
                    # Sample only until content appears. Report an upper bound
                    # including screenshot time, not a network completion time.
                    while not visible and time.monotonic() - submitted < 9:
                        time.sleep(1)
                        measure(snapshot(f'webcore-{name}-first'))
                stages = [('initial', max(0, 10 - (time.monotonic()-submitted))), ('settled', min(settle_seconds,15) if name=='fast' else settle_seconds)]
                # A short landing page is a separate check from search results.
                if name not in ('google-home', 'google-form', 'fast'):
                    stages.append(('scrolled', 3))
                for stage, delay in stages:
                    if stage == 'scrolled':
                        browser.key(q, 'pgdn')
                    if cpu and stage == 'settled':
                        for tick in range(10, delay, 10):
                            time.sleep(10)
                            label = f'webcore-{name}-cpu-{tick}'
                            measure(snapshot(label))
                            delay -= 10
                    time.sleep(delay)
                    label = f'webcore-{name}-{stage}'
                    pixels = snapshot(label)
                    measure(pixels)
                    if stage == 'settled':
                        before = browser.body(pixels)
                        if name == 'google' and not visible_text(pixels):
                            raise AssertionError('No Google result text rendered')
                    if stage == 'scrolled':
                        # Wait for the next frame, which may follow pending image loads.
                        for _ in range(15):
                            if browser.body(pixels) != before:
                                break
                            time.sleep(2)
                            pixels = snapshot(label)
                        if browser.body(pixels) == before:
                            raise AssertionError('No visible page change after Page Down: ' + address)
                    print(browser.OUT / (label + '.png'), flush=True)
                if name == 'google-form':
                    # Use the form as served, including its hidden fields.
                    browser.click(q, 366, 390)
                    for char in 'linux':
                        browser.key(q, char)
                    time.sleep(4)
                    entered = browser.shot(q, 'webcore-google-entry')
                    browser.key(q, 'ret')
                    time.sleep(settle_seconds)
                    result = snapshot('webcore-google-results')
                    if browser.body(result) == browser.body(entered):
                        raise AssertionError('Search form did not navigate')
                    # A troubleshooting page can change the title and URL while
                    # leaving the entire results area blank. Review hits manually.
                    if not visible_text(result):
                        raise AssertionError('Search submitted but no result text rendered')
                if compare_scripts and name == 'github-repo':
                    # The temporary guest starts with a fresh settings
                    # list. Keep the normal run and the opt-in reload separate.
                    browser.key(q, 'ctrl-shift-k')
                    for tick in range(10, settle_seconds+1, 10):
                        time.sleep(10)
                        snapshot(f'webcore-{name}-no-scripts-{tick}')
                    if not browser.has_paragraph(snapshot(f'webcore-{name}-no-scripts')):
                        raise AssertionError('No repository text after script toggle')
                if exercise:
                    # Keep the live page through resize, another scroll and a
                    # separate tab. A recovery screen must fail this test.
                    browser.move_pointer(q, 962, 490)
                    q.monitor('mouse_button 1')
                    time.sleep(.15)
                    browser.move_pointer(q, 1082, 490)
                    q.monitor('mouse_button 0')
                    for key in ('pgdn', 'home', 'ctrl-t', 'ctrl-w'):
                        browser.key(q, key)
                        time.sleep(3)
                        label = f'webcore-{name}-{key}'
                        snapshot(label)
            except AssertionError as error:
                # Each site boots a fresh guest. Preserve the remaining captures.
                failures.append(f'{name}: {error}')
                print(f'FAIL: {failures[-1]}', flush=True)
            finally:
                q.close()
        if failures:
            raise AssertionError('\n'.join(failures))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path)
    parser.add_argument('sites', nargs='*')
    parser.add_argument('--settle-seconds', type=int, default=30)
    parser.add_argument('--cpu', action='store_true', help='show UI and renderer CPU and capture samples every ten seconds')
    parser.add_argument('--compare-scripts', action='store_true',
                        help='repeat GitHub repository sampling after Ctrl+Shift+K')
    parser.add_argument('--exercise', action='store_true', help='also resize, scroll and switch tabs')
    args = parser.parse_args()
    capture(args.build / 'page.stripped', args.sites or ('google', 'wikipedia', 'github'), args.settle_seconds, args.cpu or args.compare_scripts, args.exercise, args.compare_scripts)
