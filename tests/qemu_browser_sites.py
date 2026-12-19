"""Capture public pages in storage-free guests. Review the PNGs manually."""
from pathlib import Path
import argparse
import tempfile
import time

import qemu_browser_test as browser
from qemu_browser_session import build


SITES = {
    'google': 'www.google.com/search?q=linux',
    'wikipedia': 'en.wikipedia.org/wiki/Linux',
    'github': 'github.com',
}


def check_worker(log, address):
    if '[page] Isolated' in log or '[page] worker exit' in log:
        raise AssertionError('Page worker stopped at ' + address)


def capture(worker, sites, settle_seconds=30):
    codes = {'/': 'slash', '.': 'dot', '?': 'shift-slash', '=': 'equal'}
    with tempfile.TemporaryDirectory() as directory:
        build(Path(directory), worker, public=True)
        for name in sites:
            address = SITES[name]
            q = browser.machine('1536M', browser.OUT / 'wyzar-webcore', monitor_port=45679)
            try:
                browser.boot(q)
                browser.key(q, 'ctrl-l')
                for c in address:
                    browser.key(q, 'shift-' + c.lower() if c.isupper() else codes.get(c, c))
                browser.shot(q, 'webcore-' + name + '-typed')
                browser.key(q, 'ret')
                for stage, delay in [('initial', 10), ('settled', settle_seconds), ('scrolled', 3)]:
                    if stage == 'scrolled':
                        browser.key(q, 'pgdn')
                    time.sleep(delay)
                    label = f'webcore-{name}-{stage}'
                    pixels = browser.shot(q, label)
                    if stage == 'settled':
                        before = browser.body(pixels)
                    if stage == 'scrolled':
                        # The thumb moves immediately. Wait for the worker's
                        # next frame, which may follow pending image loads.
                        for _ in range(15):
                            if browser.body(pixels) != before:
                                break
                            time.sleep(2)
                            pixels = browser.shot(q, label)
                        if browser.body(pixels) == before:
                            print('No visible page change after Page Down', flush=True)
                    # A script-free recovery screen also changes the pixels.
                    check_worker(q.capture('browser/' + label), address)
                    print(browser.OUT / (label + '.png'), flush=True)
            finally:
                q.close()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path)
    parser.add_argument('sites', nargs='*')
    parser.add_argument('--settle-seconds', type=int, default=30)
    args = parser.parse_args()
    capture(args.build / 'page.stripped', args.sites or SITES, args.settle_seconds)
