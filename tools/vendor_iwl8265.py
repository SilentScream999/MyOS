#!/usr/bin/env python3
"""Fetch or verify the unmodified public Intel 8265 firmware and its notice."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import urllib.request

ROOT = Path(__file__).resolve().parent.parent
DEST = ROOT / 'third_party/iwl8265'
BASE = 'https://kernel.googlesource.com/pub/scm/linux/kernel/git/firmware/linux-firmware/+/20241210/'
FILES = {
    'iwlwifi-8265-36.ucode': ('iwlwifi-8265-36.ucode', 2436632, 'd7d84c9b6a3b1976acb97a2bec7102e24a6b5d794110c0dcbd107ab5d9877e5f'),
    'LICENCE.iwlwifi_firmware': ('LICENCE.iwlwifi_firmware', 2046, '16d5040c7cf851fc693b7542e20870935b99802533ea1bfd231c377a2305e5c5'),
}

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--fetch', action='store_true', help='Download pinned public files; otherwise verify local copies only')
    args = parser.parse_args()
    if args.fetch:
        DEST.mkdir(parents=True, exist_ok=True)
    manifest = {'project': 'linux-firmware', 'tag': '20241210', 'files': {}}
    for name, (upstream, size, digest) in FILES.items():
        url = BASE + upstream + '?format=TEXT'
        data = base64.b64decode(urllib.request.urlopen(url, timeout=60).read(), validate=True) if args.fetch else (DEST / name).read_bytes()
        if len(data) != size or hashlib.sha256(data).hexdigest() != digest:
            raise SystemExit('Pinned firmware/license verification failed: ' + name)
        if args.fetch:
            (DEST / name).write_bytes(data)
        manifest['files'][name] = {'url': url, 'bytes': size, 'sha256': digest}
    path = DEST / 'UPSTREAM.json'
    if args.fetch:
        path.write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8', newline='\n')
    elif json.loads(path.read_text()) != manifest:
        raise SystemExit('Firmware provenance does not match the pinned import')
    print('PASS: unmodified Intel 8265 firmware, redistribution notice and provenance match pinned public hashes.')

if __name__ == '__main__':
    main()
