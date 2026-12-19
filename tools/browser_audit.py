"""Probe the standalone C SDK separately from the GNU C++ header adapter."""
from pathlib import Path
import re
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
# A passing header check indicates declaration availability only.
groups = {
    'Native': ['stdint.h','stdlib.h','libxml/HTMLparser.h','user/native_socket.h','user/browser/ipc.h'],
    'POSIX': ['pthread.h','sys/mman.h','sys/socket.h','poll.h','unistd.h'],
    'C++ (GNU headers)': ['string','vector','atomic','mutex','thread','condition_variable'],
    'GLib and IO': ['glib.h','glib-object.h','gio/gio.h','libsoup/soup-headers.h','libsoup/soup-session.h','sqlite3.h'],
    'Text': ['ft2build.h','hb.h','unicode/utypes.h','unicode/ubidi.h','unicode/ustring.h'],
    'Graphics': ['wpe/view-backend.h','cairo.h','pixman.h','epoxy/gl.h','xkbcommon/xkbcommon.h','stb/stb_image.h','png.h','webp/decode.h','zlib.h'],
    'Media': ['gst/gst.h'],
}
missing = []
for group, headers in groups.items():
    present, absent = [], []
    for header in headers:
        flags = (['-include','user/browser/cxx_config.h','-femulated-tls','-fno-exceptions',
                  '-fno-rtti','-D_GLIBCXX_GTHREAD_USE_WEAK=0'] if group.startswith('C++') else
                 ['-target','x86_64-elf','-nostdlibinc','-Iuser/browser/sdk',
                  '-Iuser/browser/freestanding','-Iuser/tls/libc','-Ithird_party/libxml2/include',
                  '-Ithird_party/sqlite','-Ithird_party/zlib','-Ithird_party/libpng'])
        if header in ('glib.h','glib-object.h','gio/gio.h','cairo.h','pixman.h','ft2build.h','hb.h') or header.startswith(('unicode/','epoxy/','xkbcommon/','wpe/','libsoup/','webp/','stb/')):
            # Native ports use GNU declarations. Require the actual vendored
            # include path before allowing the compiler's standard headers.
            paths = ['third_party/cairo/src','third_party/pixman/pixman',
                     'third_party/libepoxy/include','third_party/libxkbcommon/include','third_party','third_party/libwpe/include','third_party/libsoup','third_party/libwebp/src',
                     'third_party/glib','third_party/glib/glib','third_party/glib/gmodule',
                     'third_party/freetype/include','third_party/harfbuzz/src','third_party/icu/source/common']
            if not any((root/path/header).exists() for path in paths):
                absent.append(header)
                continue
            flags = ['-Iuser/browser/platform',*['-I'+p for p in paths]]
            if header.startswith('wpe/'):
                flags.append('-DWPE_COMPILATION')
        result = subprocess.run(['clang++','-std=c++20','-x','c++','-ffreestanding','-I.',
                                 *flags,'-fsyntax-only','-'],
                                input=f'#include <stddef.h>\n#include <stdio.h>\n#include <{header}>\n',
                                text=True, cwd=root, capture_output=True)
        (absent if result.returncode else present).append(header)
    missing.extend(absent)
    print(f'{group} | available: {", ".join(present) or "-"} | missing or incomplete: {", ".join(absent) or "-"}')

for elf in (root/'build/browser.elf', root/'build/webpaint.elf', root/'build/webcontent.elf', root/'build/browser/probe.elf', root/'build/browser/frame.elf'):
    if not elf.exists():
        print(f'SKIP: {elf.name} has not been built')
        continue
    undefined = subprocess.check_output(['nm','-u',elf], text=True).strip()
    headers = subprocess.check_output(['readelf','-lW',elf],text=True,stderr=subprocess.PIPE)
    if undefined or re.search(r'^\s*(INTERP|DYNAMIC)\s',headers,re.M):
        sys.exit(f'Unexpected external dependencies in {elf.name}')
    if elf.name in ('browser.elf', 'probe.elf', 'webcontent.elf'):
        symbols = subprocess.check_output(['nm', '-C', elf], text=True)
        required = []
        if elf.name == 'browser.elf':
            required += ['reader::encodeLoad(', 'reader::decodeLayout(', 'IPC::Encoder::Encoder(', 'WebCore::LayoutRect::intersect(',
                         'WebCore::Layout::BoxGeometry::contentBox(']
        if elf.name == 'webcontent.elf':
            required += ['reader::decodeLoad(', 'reader::encodeLayout(',
                         'WebCore::AtomHTMLToken::initializeAttributes(', 'WebCore::QualifiedNameCache::getOrCreate(',
                         'IPC::Decoder::create(', 'WebCore::SpaceSplitString::spaceSplitStringContainsValue(',
                         'WebCore::CSSParserTokenRange::consumeBlock(']
            if ' JSEvaluateScript' in symbols:
                if ' JS_Eval' in symbols:
                    sys.exit('Two script engines in webcontent.elf')
                required += [' JSGlobalContextCreate', ' JSEvaluateScript', 'browser_pin_stack']
                print('PASS: native JavaScriptCore in webcontent.elf')
            else:
                required += [' JS_Eval', ' JS_ExecutePendingJob']
                print('QuickJS development profile in webcontent.elf')
        if elf.name != 'webcontent.elf':
            required.append('WTF::URLParser::serializeIPv4(')
        if elf.name != 'browser.elf':
            required.append('WebCore::HTMLTokenizer::processToken(')
        if elf.name == 'webcontent.elf':
            required += ['WebCore::CSSTokenizer::tryCreate(', 'reader::construct(',
                         'WebCore::findCSSProperty(', 'WebCore::findCSSValueKeyword(']
        elif ' JSEvaluateScript' in symbols or ' JS_Eval' in symbols or (elf.name == 'browser.elf' and 'WebCore::HTMLTokenizer::processToken(' in symbols):
            sys.exit(f'Content code linked into {elf.name}')
        if elf.name == 'probe.elf':
            required += ['JSC::Yarr::checkSyntax(', 'WebKit::calculateURLCacheDiskCapacity(',
                         'WebCore::findCSSValueKeyword(', 'JSC::isNonLatin1WhiteSpace(']
        for symbol in required:
            if symbol not in symbols:
                sys.exit(f'Missing WebKit code in {elf.name}: {symbol}')
        print(f'PASS: WebKit symbols in {elf.name}')
    print(f'PASS: standalone {elf.name}, no interpreter, dynamic section or undefined symbols')
if missing and '--require-all' in sys.argv:
    sys.exit('Target SDK is incomplete')
