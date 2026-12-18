"""Probe the native browser target, deliberately excluding the host SDK."""
from pathlib import Path
import re
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
# A passing header check indicates declaration availability only.
groups = {
    'Native': ['stdint.h','stdlib.h','libxml/HTMLparser.h','user/native_socket.h'],
    'POSIX': ['pthread.h','sys/mman.h','sys/socket.h','poll.h','unistd.h'],
    'C++': ['string','vector','atomic','mutex','thread'],
    'GLib and IO': ['glib.h','gio/gio.h','libsoup/soup.h','sqlite3.h'],
    'Text': ['ft2build.h','hb.h','unicode/utypes.h'],
    'Graphics': ['epoxy/gl.h','xkbcommon/xkbcommon.h','jpeglib.h','png.h','webp/decode.h','zlib.h'],
    'Media': ['gst/gst.h'],
}
missing = []
for group, headers in groups.items():
    present, absent = [], []
    for header in headers:
        result = subprocess.run(['clang++','-std=c++20','-x','c++','-ffreestanding','-target',
                                 'x86_64-elf','-nostdlibinc','-I.','-Iuser/tls/libc',
                                 '-Ithird_party/libxml2/include','-fsyntax-only','-'],
                                input=f'#include <stddef.h>\n#include <stdio.h>\n#include <{header}>\n',
                                text=True, cwd=root, capture_output=True)
        (absent if result.returncode else present).append(header)
    missing.extend(absent)
    print(f'{group} | available: {", ".join(present) or "-"} | missing or incomplete: {", ".join(absent) or "-"}')

elf = root/'build/browser.elf'
if elf.exists():
    undefined = subprocess.check_output(['nm','-u',elf], text=True).strip()
    headers = subprocess.check_output(['readelf','-lW',elf],text=True,stderr=subprocess.PIPE)
    if undefined or re.search(r'^\s*(INTERP|DYNAMIC)\s',headers,re.M):
        sys.exit('Unexpected external dependencies in browser.elf')
    print('PASS: standalone ELF, no interpreter, dynamic section or undefined symbols')
if missing and '--require-all' in sys.argv:
    sys.exit('Target SDK is incomplete')
