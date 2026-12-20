"""Build the extended native WebCore link set from the pinned WPE release."""
from pathlib import Path
import re
import shlex
import subprocess
import sys
from webcore_platform import build_platform
from optimize_browser_blur import optimize as optimize_blur

root = Path(__file__).resolve().parents[1]
out = Path(sys.argv[1]).resolve()
source = out / 'wpe/Source/WebCore'
graphics = source / 'platform/graphics'
derived = out / 'build/WebCore/DerivedSources'
core = out / 'core'
core.mkdir(exist_ok=True)
more = out / 'more'
command = (out / 'obj/WebCore.flags').read_text()
existing = {Path(p).stem for p in (out / 'webcore-units.txt').read_text().splitlines()}
rules = ['.DELETE_ON_ERROR:', '.PHONY: all', 'all:']
objects = []
deps = []
compiled = set()


def write(path, text):
    if not path.exists() or path.read_text() != text:
        path.write_text(text)


def unit(key, body, profile='base'):
    flags = profiles[profile]
    path = core / (key + '.cpp')
    write(path, body)
    target = '../core/' + key
    deps.append(target + '.d')
    objects.append(core / (key + '.o'))
    # The measured software filter hot path favors speed over code size.
    hot = 'WyzarGaussianBlur.cpp' in body
    compiler = command.replace('-Os', '-O3') if hot else command
    prefix = '-include prefix.h' if hot else '-include-pch dom.pch'
    stamp = core / (key + '.compile')
    if hot:
        write(stamp, compiler + ' ' + prefix + '\n')
    extra = ' ' + str(stamp) if hot else ''
    rules.extend([f'all: {target}.o', f'{target}.o: {path} dom.pch ../core/{profile}.flags{extra}',
                  '\t@echo Compiling $@',
                  f'\t@{compiler} {prefix} {flags} -MD -MP -MF {target}.d -c "$<" -o "$@"'])


common = shlex.join(['-I' + str(source / 'platform' / name) for name in ('video-codecs', 'image-decoders')])
fonts = shlex.join(['-DCAIRO_HAS_FT_FONT=1', '-I' + str(graphics / 'harfbuzz'),
                    *['-I' + str(root / 'third_party' / name) for name in
                      ('freetype/include', 'harfbuzz/src', 'cairo/src')]])
profiles = {
    'base': common,
    'guest': common + ' ' + shlex.join(['-I' + str(source / name) for name in (
        'platform/glib', 'platform/network/glib', 'platform/playstation', 'platform/graphics/glib',
        'platform/network/soup', 'platform/text', 'crypto', 'crypto/algorithms', 'crypto/keys',
        'crypto/parameters', 'bindings/js')]),
    'fonts': common + ' ' + fonts,
    'glib': common + ' -I' + str(source / 'platform/glib') + ' -I' + str(source / 'platform/network/glib'),
}
tls = root / 'third_party/mbedtls'
crypto = tls / 'tf-psa-crypto'
profiles['digest'] = profiles['guest'] + ' ' + shlex.join([
    '-DMBEDTLS_CONFIG_FILE="user/tls/config.h"', '-DTF_PSA_CRYPTO_CONFIG_FILE="user/tls/crypto_config.h"',
    '-I' + str(root), '-I' + str(tls / 'include'), '-I' + str(tls / 'library'),
    *['-I' + str(crypto / path) for path in ('include', 'core', 'platform', 'utilities', 'extras',
                                             'dispatch', 'drivers/builtin/include', 'drivers/builtin/src')]])
write(core / 'pnglibconf.h', (root / 'user/browser/sdk/pnglibconf.h').read_text())
profiles['png'] = profiles['fonts'] + ' ' + shlex.join([
    '-I' + str(path) for path in (core, root / 'third_party/libpng', root / 'third_party/zlib',
                                  source / 'platform/image-decoders/png')])
for profile, flags in profiles.items():
    write(core / (profile + '.flags'), flags)


# Use the same face for metrics, glyph mapping and complex-text shaping.
# The static font port has no Fontconfig database or user-installed fonts.
def section(text, start, stop):
    begin = text.index(start)
    return text[begin:text.index(stop, begin)]


def port_fonts():
    cairo = (graphics / 'cairo/CairoUtilities.h').read_text()
    lock = section(cairo, 'class CairoFtFaceLocker', '#endif')
    prefix = '''#include <cairo-ft.h>
#include <wtf/RecursiveLockAdapter.h>
namespace WebCore {
inline RecursiveLock& cairoFontLock()
{
    static RecursiveLock lock;
    return lock;
}
''' + lock + '}\n'
    for name in ('freetype/SimpleFontDataFreeType', 'freetype/GlyphPageTreeNodeFreeType',
                 'harfbuzz/ComplexTextControllerHarfBuzz', 'harfbuzz/FontDescriptionHarfBuzz',
                 'cairo/FontCairoHarfbuzzNG'):
        path = graphics / (name + '.cpp')
        text = path.read_text()
        text = text.replace('#include <fontconfig/fcfreetype.h>', prefix)
        text = text.replace('FcFreeTypeCharIndex(', 'FT_Get_Char_Index(')
        if path.stem == 'SimpleFontDataFreeType':
            text = text.replace(section(text, '    FcChar8* fontConfigFamilyName;', '\n}'), '')
            text = text.replace(section(text, '    return Font::create(FontPlatformData(cairo_', '\n}'),
                                '''    return Font::create(FontPlatformData(scaleFactor * m_platformData.size(),
        m_platformData.syntheticBold(), m_platformData.syntheticOblique(), fontDescription.orientation(),
        m_platformData.widthVariant(), m_platformData.textRenderingMode()), origin(), IsInterstitial::No);''')
            # Font.cpp already supplies this method on our platform.
            text = text.replace(section(text, 'bool Font::variantCapsSupportedForSynthesis', 'bool Font::platformSupportsCodePoint'), '')
        if path.stem == 'ComplexTextControllerHarfBuzz':
            hb = (graphics / 'harfbuzz/HbUniquePtr.h').read_text()
            text = text.replace('#include "HbUniquePtr.h"', section(hb, '#include <hb.h>', '#endif // USE(HARFBUZZ)'))
            text = text.replace('#include <hb-ft.h>\n#include <hb-icu.h>', prefix + '''
#include <unicode/uscript.h>
extern "C" hb_face_t* wyzar_reference_hb_face(void*);''')
            text = text.replace(section(text, '    auto* fcPattern =', '    // 3. Font features'), '')
            text = text.replace('hb_ft_face_create_cached(ftFace)', 'wyzar_reference_hb_face(ftFace)')
            text = text.replace('hb_icu_script_to_script(run.script)',
                                'hb_script_from_string(uscript_getShortName(run.script), -1)')
        unit(path.stem, text, 'fonts')


port_fonts()
# Split the upstream unity groups before filtering to cap peak memory.
# The offline profile builds structured cloning and digest algorithms
# individually in webcore_platform.py.
excluded = {'bindings/js/SerializedScriptValue.cpp'}
for group in sorted((derived / 'unified-sources').glob('UnifiedSource-*.cpp')):
    files = re.findall('^#include "([^"]+)"', group.read_text(), re.M)
    for offset in range(0, len(files), 10):
        includes = []
        for name in files[offset:offset+10]:
            if Path(name).stem in existing or name in excluded or name.startswith('crypto/'):
                continue
            path = source / name
            if not path.exists():
                path = derived / name
            if not path.is_file() or path in compiled:
                raise SystemExit(f'Missing or duplicate WebCore input {path}')
            compiled.add(path)
            if name == 'platform/graphics/filters/software/FEGaussianBlurSoftwareApplier.cpp':
                original=path
                path=core/'WyzarGaussianBlur.cpp'
                write(path,optimize_blur(original.read_text(),root/'user/browser/webcore/BlurAverage.h'))
            if name == 'platform/graphics/MediaPlayer.cpp':
                text=path.read_text()
                marker='    haveMediaEnginesVector() = true;'
                if text.count(marker)!=1:raise SystemExit('Unexpected media engine registry')
                text=text.replace('namespace WebCore {', 'namespace WebCore {\nvoid wyzarRegisterMediaEngine(MediaEngineRegistrar);',1)
                path=core/'WyzarMediaPlayer.cpp'
                write(path,text.replace(marker,'    wyzarRegisterMediaEngine(addMediaEngine);\n'+marker))
            if name == 'xml/parser/XMLDocumentParserLibxml2.cpp':
                includes.append('#define LIBXML_PUSH_ENABLED 1\n')
            includes.append(f'#include "{path}"\n')
        if includes:
            body = ''.join(includes)
            glib = 'RemoteCommandListener.cpp' in body or 'DNSResolveQueue.cpp' in body
            key = group.stem.removeprefix('UnifiedSource-') + '-' + str(offset // 10)
            unit(key, body, 'glib' if glib else 'base')
# Some generated bindings have an explicit no-unify annotation.
cmake = (out / 'build/Source/WebCore/CMakeFiles/WebCore.dir/build.make').read_text()
for name in re.findall(r'\.cpp\.o: WebCore/DerivedSources/([^/\n]+\.cpp)$', cmake, re.M):
    path = derived / name
    if path.stem not in existing and path not in compiled:
        unit('generated-' + path.stem, f'#include "{path}"\n')
        compiled.add(path)

# JSCOnly does not select the WPE-specific message handlers and ICU
# locale factory. The bindings still call them. The streams implementation
# also has a no-unify rule in the source tree.
for name in (
    'bindings/js/JSDOMBindingFacade', 'Modules/streams/StreamPipeToUtilities',
    'loader/CustomHeaderFields', 'platform/text/LocaleICU',
    'page/UserMessageHandler', 'page/UserMessageHandlersNamespace', 'page/UserMessageHandlerDescriptor',
    'page/WebKitBuffer', 'page/WebKitBufferNamespace', 'page/WebKitJSHandle',
    'page/WebKitNamespace', 'page/WebKitNodeSnapshot',
):
    path = source / (name + '.cpp')
    if path.stem not in existing and path not in compiled:
        unit('port-' + path.stem, f'#include "{path}"\n')
        compiled.add(path)

# Compile the pinned Soup request variant codecs independently of the
# Soup transport. The browser service still owns the HTTPS connection.
soup = (source / 'platform/network/soup/ResourceRequestSoup.cpp').read_text()
codecs = section(soup, 'ResourceRequest ResourceRequest::fromResourceRequestData', '} // namespace WebCore')
unit('soup-request-ipc', '#include "ResourceRequest.h"\nnamespace WebCore {\n' + codecs + '}\n')

build_platform(source, unit)
rules.append('-include ' + ' '.join(deps))
write(core / 'engine.mk', '\n'.join(rules) + '\n')
subprocess.run(['make', '-C', more, '--no-print-directory', '-j' + sys.argv[2],
                '-f', '../core/engine.mk', 'all'], check=True)
write(out / 'engine.rsp', ''.join(str(obj) + '\n' for obj in objects))
print(f'Extended WebCore set includes {len(compiled)} grouped sources plus font and guest platform units.')
