"""Generate the full upstream bindings and compile the Wyzar WebCore port slice."""
import hashlib
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import tarfile

ROOT = Path(__file__).resolve().parents[1]
PORT = ROOT / 'user/browser/webcore'
archives, sdk, jsc, out = (Path(a).resolve() for a in sys.argv[1:5])
ruby, jobs = sys.argv[5:]
if (out == jsc or out in jsc.parents or jsc in out.parents or
        any(c.isspace() for c in str(out) + str(jsc) + str(sdk))):
    raise SystemExit('Use separate build directories and SDK paths without spaces')
if not (jsc / 'build/lib/libJavaScriptCore.a').exists():
    raise SystemExit('Build webkit-jsc-source with the same JSC_BUILD and WK_SDK first')
tree = out / 'wpe'
source = tree / 'Source'
build = out / 'build'
api = out / 'api'
inc = out / 'include'
obj = out / 'obj'
for directory in (build, inc, obj, api / 'wpe', api / 'WebKit'):
    directory.mkdir(exist_ok=True, parents=True)

def write(path, data):
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)

def run(*args, **kwargs):
    subprocess.run(args, check=True, **kwargs)

def archive(name, sha):
    path = archives / (name + '.tar.xz')
    if not path.exists() or hashlib.sha256(path.read_bytes()).hexdigest() != sha:
        raise SystemExit(f'Missing or incorrect source archive: {path}')
    return path

def stage_headers(folder, dest):
    for path in folder.rglob('*.h'):
        target = dest / path.relative_to(folder)
        target.parent.mkdir(parents=True, exist_ok=True)
        write(target, path.read_bytes())

def patch(name, before, after, count=1):
    path = source / name
    text = path.read_text()
    if text.count(after) == count:
        return
    if text.count(before) != count:
        raise SystemExit(f'Unexpected source in {path}')
    write(path, text.replace(before, after).encode())

# Start from the signed-off release digest. A previous reader extraction
# can have different tokenizer declarations even with the same version.
release = 'wpewebkit-2.54.5'
if not (tree / '.release').is_file():
    upstream = archive(release, 'f9b8bad19d2873a5a433b2d69877319ad1d910cb10fce7d35e2ae8ac42f6f77c')
    tree.mkdir(exist_ok=True)
    run('tar', '-xf', upstream, '-C', tree, '--strip-components=1')
    options = source / 'cmake/OptionsJSCOnly.cmake'
    shutil.copyfile(options, out / 'base.cmake')
    (tree / '.release').write_text(release)
if (tree / '.release').read_text() != release:
    raise SystemExit('Use a new WEBCORE_BUILD directory for this release')

write(source / 'cmake/OptionsJSCOnly.cmake', (out / 'base.cmake').read_bytes() + (PORT / 'Options.cmake').read_bytes())
for kind in ('WebCore', 'WebKit'):
    write(source / kind / 'PlatformJSCOnly.cmake', (PORT / (kind + '.cmake')).read_bytes())
for name in ('PlatformOS.h', 'URLParser.h'):
    write(source / 'WTF/wtf' / name, (ROOT / 'third_party/webkit/WTF/wtf' / name).read_bytes())
condition = 'PLATFORM(PLAYSTATION) || PLATFORM(HAIKU)'
# The guest has a bounded queue and two TLS lanes. Honour the same opt-out
# for speculative module fetches as for other preload hints. The module
# loader still resolves all script tags, static imports and dynamic imports.
patch('WebCore/loader/LinkLoader.cpp', '\n    if (params.relAttribute.isLinkModulePreload) {',
      '\n    if (params.relAttribute.isLinkModulePreload && !document.settings().linkPreloadEnabled())\n'
      '        return nullptr;\n    if (params.relAttribute.isLinkModulePreload) {')
patch('WebCore/accessibility/AXCoreObject.h', condition, condition + ' || OS(WYZAR)', 2)
# In a non-unity build this TU needs the definition of GlobalPropertyInfo.
patch('WebCore/bindings/js/JSDOMWindowBase.cpp', '#include "JSDOMWindowBase.h"',
      '#include "JSDOMWindowBase.h"\n#include <JavaScriptCore/JSGlobalObjectInlines.h>')
patch('WebCore/html/parser/AtomHTMLToken.h', '#include "HTMLNameCache.h"',
      '#include "Attribute.h"\n#include "HTMLNameCache.h"')
# GLib objects are available, but WTF uses its generic event loop.
patch('WebCore/platform/RunLoopObserver.h', '#elif USE(GLIB)\nusing PlatformRunLoopObserver',
      '#elif USE(GLIB_EVENT_LOOP)\nusing PlatformRunLoopObserver')
patch('WebCore/platform/RunLoopObserver.h', '#if USE(CF) || USE(GLIB)\n',
      '#if USE(CF) || USE(GLIB_EVENT_LOOP)\n')

third = ROOT / 'third_party'
# Build only the FreeType backend from the same release as the in-tree
# image backend. This keeps the extra dependency out of the reader.
cairo = archive('cairo-1.18.4', '445ed8208a6e4823de1226a74ca319d3600e83f6369f99b14265006599c32ccb')
with tarfile.open(cairo) as files:
    write(out / 'cairo-ft-font.c', files.extractfile('cairo-1.18.4/src/cairo-ft-font.c').read())
write(inc / 'WyzarFont.h', (PORT / 'WyzarFont.h').read_bytes())
# Wyzar read-only handles are immutable copies. Populate out-of-line
# message bodies before taking the snapshot, including large HTML loads.
patch('WebKit/Platform/IPC/unix/UnixMessage.h', '''        auto handle = oolMessageBody->createHandle(WebCore::SharedMemory::Protection::ReadOnly);
        if (!handle)
            return false;

        m_messageInfo.setBodyOutOfLine();
        memcpySpan(oolMessageBody->mutableSpan(), m_body);''', '''        memcpySpan(oolMessageBody->mutableSpan(), m_body);
        auto handle = oolMessageBody->createHandle(WebCore::SharedMemory::Protection::ReadOnly);
        if (!handle)
            return false;

        m_messageInfo.setBodyOutOfLine();''')
# The browser broker owns network access. Install the same restricted
# loader before WebProcess creates any pages or initializes WebCore.
process = 'WebKit/WebProcess/WebProcess.cpp'
patch(process, '#include "WebProcess.h"', '#include "WebProcess.h"\nextern "C" void wyzarInstallStrategies();')
patch(process, '    WebPlatformStrategies::initialize();', '    wyzarInstallStrategies();')
# Every frame in a guest page lives in this process. Let WebCore install its
# local port registry lazily. The WebKit provider waits for a NetworkProcess
# reply even when both ends of a MessageChannel are in the same process.
patch(process, '    MessagePortChannelProvider::setSharedProvider(WebMessagePortChannelProvider::singleton());',
      '    // Wyzar uses the default in-process WebCore message port provider.')
# Forward native exceptions and console API messages to the guest when linked.
console_client = 'WebCore/page/FrameConsoleClient.cpp'
patch(console_client, 'static int muteCount = 0;', '''static int muteCount = 0;
extern "C" void wyzarConsole(bool, unsigned, unsigned, unsigned, const String&, const String&) __attribute__((weak));
static void guestConsole(LocalFrame& frame, Inspector::ConsoleMessage& entry)
{
    if (wyzarConsole)
        wyzarConsole(frame.isMainFrame(), entry.level() == MessageLevel::Error ? 2u : entry.level() == MessageLevel::Warning ? 1u : 0u,
            entry.line(), entry.column(), entry.url(), entry.message());
}''')
patch(console_client, '    if (!page->usesEphemeralSession()) {',
      '    guestConsole(frame.get(), *consoleMessage);\n    if (!page->usesEphemeralSession()) {')
patch(console_client, '    auto columnNumber = message->column();',
      '    auto columnNumber = message->column();\n    guestConsole(m_frame.get(), *message);')

# No upstream drawing backend is enabled for the software-only guest.
# Use the Cairo factory from WebPageWyzar. Without this guard
# Clang emits a zero-byte function for the empty conditional body.
drawing = 'WebKit/WebProcess/WebPage/DrawingArea.cpp'
factory = 'RefPtr<DrawingArea> DrawingArea::create('
constructor = 'DrawingArea::DrawingArea(DrawingAreaIdentifier'
patch(drawing, factory, '#if USE(COORDINATED_GRAPHICS) || USE(TEXTURE_MAPPER) || USE(GRAPHICS_LAYER_WC)\n' + factory)
patch(drawing, constructor, '#endif // platform factory\n' + constructor)
font_data = 'WebCore/platform/graphics/FontPlatformData.cpp'
# With OpenType math disabled the non-special constructor still needs
# an ordinary body. C++ cannot default a constructor taking FontPlatformData.
patch('WebCore/platform/graphics/opentype/OpenTypeMathData.cpp',
      'OpenTypeMathData::OpenTypeMathData(const FontPlatformData&) = default;',
      'OpenTypeMathData::OpenTypeMathData(const FontPlatformData&) { }')
# Use the Cairo/HarfBuzz cluster fallback in the extended engine.
patch('WebCore/platform/graphics/FontCascade.cpp',
      '#if !PLATFORM(COCOA) && !USE(HARFBUZZ)',
      '#if !PLATFORM(COCOA) && !USE(HARFBUZZ) && !OS(WYZAR)')
# The guest libxml variant enables push parsing and has no output VFS.
patch('WebCore/xml/parser/XMLDocumentParserLibxml2.cpp',
      '        xmlRegisterOutputCallbacks(matchFunc, openFunc, writeFunc, closeFunc);',
      '#ifdef LIBXML_OUTPUT_ENABLED\n        xmlRegisterOutputCallbacks(matchFunc, openFunc, writeFunc, closeFunc);\n#endif')
# The Wyzar run loop supports timer expiry at default priority only.
patch('WebKit/NetworkProcess/glib/DNSCache.cpp',
      '    m_expiredTimer.setPriority(RunLoopSourcePriority::ReleaseUnusedResourcesTimer);',
      '#if !OS(WYZAR)\n    m_expiredTimer.setPriority(RunLoopSourcePriority::ReleaseUnusedResourcesTimer);\n#endif')
patch('WebCore/platform/MainThreadSharedTimer.cpp',
      '#if USE(GLIB)\n    m_timer.setPriority(RunLoopSourcePriority::MainThreadSharedTimer);',
      '#if USE(GLIB) && !OS(WYZAR)\n    m_timer.setPriority(RunLoopSourcePriority::MainThreadSharedTimer);')
patch(font_data, '#include "FontPlatformData.h"', '#include "FontPlatformData.h"\n#include "WyzarFont.h"')
patch(font_data, ', m_customPlatformData(customPlatformData)\n{\n}',
      ', m_customPlatformData(customPlatformData)\n{\n    updateSize(m_metadata.pointSize);\n}', 2)
patch(font_data, '    m_metadata.pointSize = size;',
      '    m_metadata.pointSize = size;\n'
      '    m_scaledFont = adoptRef(wyzar_scaled_font(size, syntheticBold(), syntheticOblique()));')
for name in ('cairo/src/cairo.h', 'cairo/src/cairo-features.h', 'cairo/src/cairo-version.h',
             'cairo/src/cairo-deprecated.h', 'sqlite/sqlite3.h', 'zlib/zlib.h', 'zlib/zconf.h'):
    write(inc / Path(name).name, (third / name).read_bytes())
write(inc / 'cxx_config.h', (ROOT / 'user/browser/cxx_config.h').read_bytes())
stage_headers(third / 'libxml2/include', inc)
stage_headers(third / 'libxkbcommon/include', inc)
stage_headers(third / 'glib', out / 'glib')
stage_headers(third / 'libsoup', out / 'soup')
write(out / 'glib/glibconfig.h', (ROOT / 'user/browser/platform/glibconfig.h').read_bytes())
write(out / 'soup/libsoup/soup.h', (PORT / 'soup.h').read_bytes())
soup = archive('libsoup-3.6.6', '51ed0ae06f9d5a40f401ff459e2e5f652f9a510b7730e1359ee66d14d4872740')
service_headers = '''auth/soup-auth.h
auth/soup-auth-manager.h
cookies/soup-cookie-jar-db.h
cookies/soup-cookie-jar-text.h
hsts/soup-hsts-enforcer.h
hsts/soup-hsts-enforcer-db.h
soup-logger.h
soup-session-feature.h
content-sniffer/soup-content-sniffer.h
websocket/soup-websocket-extension-manager.h'''.split()
with tarfile.open(soup) as files:
    for name in service_headers + ['websocket/soup-websocket.h', 'cookies/soup-cookie.h',
                                   'cookies/soup-cookie-jar.h', 'hsts/soup-hsts-policy.h']:
        write(out / 'soup/libsoup' / Path(name).name, files.extractfile('libsoup-3.6.6/libsoup/' + name).read())

# Keep the service's private libsoup headers separate from the public
# message-only subset used by the renderer and Wyzar browser.
cookies = out / 'service-soup'
cookies.mkdir(exist_ok=True)
cookie_units = ('soup-misc', 'soup-cookie', 'soup-cookie-jar', 'soup-date-utils', 'soup-uri-utils')
with tarfile.open(soup) as files:
    for entry in files:
        name = Path(entry.name).name
        if not entry.isfile() or not entry.name.startswith('libsoup-3.6.6/libsoup/'):
            continue
        if name == 'soup.h' or not (name.endswith('.h') or name in {unit + '.c' for unit in cookie_units}):
            continue
        data = files.extractfile(entry).read()
        if name == 'soup-message-private.h':
            data = data.replace(b'auth/soup-auth.h', b'soup-auth.h').replace(
                b'content-sniffer/soup-content-sniffer.h', b'soup-content-sniffer.h')
        write(cookies / name, data)
headers = ['soup-cookie-jar.h', *service_headers, 'soup-date-utils.h', 'soup-tld.h']
write(cookies / 'soup.h', (PORT / 'soup.h').read_bytes() + (
    ''.join(f'#include "{Path(header).name}"\n' for header in headers)
    + 'GType soup_cookie_jar_accept_policy_get_type(void);\n'
    + '#define SOUP_TYPE_COOKIE_JAR_ACCEPT_POLICY (soup_cookie_jar_accept_policy_get_type())\n'
).encode())
write(cookies / 'CookiePolicy.c', (PORT / 'CookiePolicy.c').read_bytes())

os.environ['LD_LIBRARY_PATH'] = os.pathsep.join(filter(None, [
    str(sdk / 'lib/x86_64-linux-gnu'), os.getenv('LD_LIBRARY_PATH')]))
patch('WebCore/platform/graphics/MediaPlayer.h',
      '    WirelessPlayback,\n    Remote\n};', '    WirelessPlayback,\n    Remote,\n    Wyzar\n};')
patch('WebCore/platform/graphics/MediaPlayerEnums.h',
      '    WirelessPlayback,\n};', '    WirelessPlayback,\n    Wyzar,\n};')
patch('WebKit/Shared/WebCoreArgumentCoders.serialization.in',
      '    CocoaWebM,\n    WirelessPlayback\n};', '    CocoaWebM,\n    WirelessPlayback,\n    Wyzar\n};')
patch('WebKit/WebProcess/WebPage/WebPage.cpp',
      '            Ref<PlatformMediaSessionManager> manager = RemoteMediaSessionManager::create(*protectedThis);',
      '            RefPtr<PlatformMediaSessionManager> manager = PlatformMediaSessionManager::create(protectedThis->identifier());\n            if (!manager)\n                return nullptr;')
compiler = sdk / 'bin/clang++-20'
cache = (jsc / 'build/CMakeCache.txt').read_text()
flags = shlex.split(re.search(r'^CMAKE_CXX_FLAGS:STRING=(.*)$', cache, re.M)[1])
flags[flags.index('-include') + 1] = str(inc / 'cxx_config.h')
if not {'-D__wyzar__', '-femulated-tls', '-mno-red-zone', '-fno-rtti'} <= set(flags):
    raise SystemExit('Unexpected JavaScriptCore target flags')
run('cmake', '-G', 'Unix Makefiles', '-S', tree, '-B', build, '-DPORT=JSCOnly', '-DENABLE_VIDEO=ON',
    '-DENABLE_STATIC_JSC=ON', '-DENABLE_C_LOOP=ON', '-DUSE_SYSTEM_MALLOC=ON',
    '-DUSE_HEADER_MAPS=OFF', '-DCMAKE_BUILD_TYPE=Release',
    '-DWYZAR_PORTS=' + str(ROOT / 'build/browser'),
    '-DCMAKE_CXX_COMPILER=' + str(compiler), '-DCMAKE_C_COMPILER=' + str(sdk / 'bin/clang-20'),
    '-DCMAKE_CXX_FLAGS=' + shlex.join(flags), '-DCMAKE_CXX_FLAGS_RELEASE=-Os -DNDEBUG',
    '-DRUBY_EXECUTABLE=' + (shutil.which(ruby) or ruby), '-DUSE_LCMS=OFF', '-DUSE_WOFF2=OFF',
    *['-DENABLE_' + item + '=OFF' for item in ('JIT', 'WEBASSEMBLY', 'SAMPLING_PROFILER',
      'WEB_AUDIO', 'XSLT', 'WEBGL', 'VIDEO_USES_ELEMENT_FULLSCREEN')])
config = (build / 'cmakeconfig.h').read_text().splitlines()
for flag in ('ENABLE_JIT 0', 'ENABLE_C_LOOP 1', 'ENABLE_WEBASSEMBLY 0', 'ENABLE_VIDEO 1', 'USE_CAIRO 1'):
    if '#define ' + flag not in config:
        raise SystemExit('Incorrect WebCore configuration for ' + flag)

def make(*targets):
    run('make', '-C', build, '--no-print-directory', '-j' + jobs, *targets)

# Bindings generate the JS*.cpp files consumed by the other source rules.
make('WTF_CopyPreferences', 'JavaScriptCoreSharedScripts')
make('WebCoreBindings')
make('WebCoreGeneratedSources')
make('bmalloc_CopyHeaders', 'bmalloc_CopyPrivateHeaders', 'WTF_CopyHeaders',
     'JavaScriptCore_CopyHeaders', 'JavaScriptCore_CopyPrivateHeaders',
     'WebCore_CopyPrivateHeaders', 'PAL_CopyHeaders')
make('-f', 'Source/WebKit/CMakeFiles/WebKit.dir/build.make',
     *['WebKit/DerivedSources/' + name + '.h' for name in (
         'WebPageMessages', 'SharedPreferencesForWebProcess', 'GeneratedSerializers',
         'WebAutomationSessionProxyScriptSource', 'WebKitLogDefinitions', 'AutomationProtocolObjects', 'WebDriverBidiProtocolObjects')])


def forward(directory, header):
    link = directory / header.name
    if not link.exists():
        link.symlink_to(header)

for name in ('glib', 'unix'):
    forward(build / 'WTF/Headers/wtf', source / 'WTF/wtf' / name)
# Use PAL's own target flags and generated unity files. Build the archive
# directly so CMake does not rebuild a second copy of the JSC runtime.
pal_dir = 'Source/WebCore/PAL/pal/CMakeFiles/PAL.dir'
pal_make = ['make', '-C', build, '--no-print-directory', '-f', pal_dir + '/build.make']
run(*pal_make, pal_dir + '/depend')
run(*pal_make, '-j' + jobs, 'lib/libPAL.a')
for name in ('graphics/cairo', 'network/soup'):
    for header in (source / 'WebCore/platform' / name).glob('*.h'):
        forward(build / 'WebCore/PrivateHeaders/WebCore', header)
for name in ('Shared/API/c', 'UIProcess/API/C', 'WebProcess/InjectedBundle/API/c'):
    for header in (source / 'WebKit' / name).glob('*.h'):
        forward(api / 'WebKit', header)

# Generate the WPEPlatform API without requiring a host GLib install.
platform = source / 'WebKit/WPEPlatform'
wpe = platform / 'wpe'
config = (wpe / 'WPEConfig.h.in').read_text().replace(
    '#cmakedefine WPE_PLATFORM_HEADLESS', '#define WPE_PLATFORM_HEADLESS 1')
write(api / 'wpe/WPEConfig.h', re.sub('^#cmakedefine .*$', '', config, flags=re.M).encode())
version = (wpe / 'WPEVersion.h.in').read_text()
for field, value in zip(('MAJOR', 'MINOR', 'MICRO'), release.split('-')[1].split('.')):
    version = version.replace(f'@PROJECT_VERSION_{field}@', value)
write(api / 'wpe/WPEVersion.h', version.encode())
glib = archive('glib-2.86.5', 'ce85a947bb8b3c0204dbeff79aec39bcb46371c6fafb64ba5b8726c71e038d5f')
with tarfile.open(glib) as files:
    write(cookies / 'gdate.c', files.extractfile('glib-2.86.5/glib/gdate.c').read())
    write(out / 'glib-mkenums', files.extractfile('glib-2.86.5/gobject/glib-mkenums.in').read())
headers = (platform / 'CMakeLists.txt').read_text().split('set(WPEPlatform_INSTALLED_HEADERS')[1].split(')')[0]
installed = [wpe / filename for filename in re.findall(r'WPEPlatform/wpe/(\w+\.h)', headers)]
enums = subprocess.check_output([sys.executable, out / 'glib-mkenums', '--template',
                                 wpe / 'WPEEnumTypes.h.in', *installed], text=True)
enums = enums.replace('w_pe', 'wpe').replace('WPE_TYPE_PE', 'WPE_TYPE')
enums = enums.replace('WPE_TYPEEGL', 'WPE_TYPE_EGL').replace('wpeegl', 'wpe_egl')
write(api / 'wpe/WPEEnumTypes.h', enums.encode())

# Use real CMake target defines and search paths. Build individual translation
# units rather than unity files to make missing port dependencies visible.
units = {
    'WebCore': '''
        platform/network/soup/CookieSoup platform/network/soup/URLSoup
        platform/network/glib/NetworkStateNotifierGLib
        platform/network/soup/SoupNetworkSession platform/network/soup/NetworkStorageSessionSoup
        workers/service/server/SWServer
        platform/graphics/cairo/ShareableBitmapCairo
        bindings/js/JSDOMGlobalObject dom/DOMImplementation dom/DocumentFragment dom/ContainerNode
        dom/ScriptExecutionContext dom/EventLoop dom/WindowEventLoop dom/EventTarget
        platform/ThreadGlobalData platform/ThreadTimers platform/Timer xml/DOMParser
        html/parser/HTMLConstructionSite html/parser/HTMLElementStack html/parser/HTMLFormattingElementList
        html/parser/HTMLParserScheduler html/parser/HTMLScriptRunner html/parser/HTMLNameCache
        dom/QualifiedName style/StyleScope
        DerivedSources/NodeName DerivedSources/Namespace DerivedSources/EventNames DerivedSources/SVGNames
        DerivedSources/MathMLNames DerivedSources/XLinkNames DerivedSources/XMLNames
        DerivedSources/JSEventTarget DerivedSources/JSDOMWindow
        dom/Document dom/Element dom/Node page/Page html/HTMLDocument
        html/parser/HTMLDocumentParser html/parser/HTMLParserOptions html/parser/HTMLTreeBuilder
        html/parser/HTMLTokenizer html/parser/HTMLEntityParser html/parser/HTMLEntitySearch
        platform/graphics/cairo/CairoUtilities platform/graphics/cairo/CairoOperations
        platform/graphics/cairo/RefPtrCairo platform/graphics/cairo/GraphicsContextCairo
        platform/text/SegmentedString css/StyleSheetContents css/parser/CSSParser
        css/parser/CSSParserContext css/parser/CSSParserObserverWrapper css/parser/CSSParserToken
        css/parser/CSSParserTokenRange css/parser/CSSTokenizer css/parser/CSSTokenizerInputStream
        style/StyleResolver style/StyleTreeResolver rendering/RenderView rendering/RenderBlock
        rendering/RenderTreeAsText rendering/updating/RenderTreeBuilder
        layout/formattingContexts/block/BlockFormattingContext
        layout/formattingContexts/inline/InlineFormattingContext layout/layouttree/LayoutBoxGeometry
        DerivedSources/HTMLNames DerivedSources/TagName DerivedSources/HTMLEntityTable
        DerivedSources/CSSPropertyNames DerivedSources/CSSValueKeywords
        DerivedSources/JSDocument DerivedSources/JSElement DerivedSources/JSNode
    ''',
    'WebKit': '''
        WebProcess/WebProcess WebProcess/WebPage/WebPage UIProcess/WebPageProxy
        NetworkProcess/storage/OriginStorageManager
        NetworkProcess/storage/LocalStorageManager
        NetworkProcess/storage/IDBStorageManager
        NetworkProcess/Cookies/soup/WebCookieManagerSoup
        NetworkProcess/glib/WebKitCachedResolver
        NetworkProcess/glib/WebKitOverridingResolver
        NetworkProcess/soup/NetworkSessionSoup
        NetworkProcess/cache/PrefetchCache
        NetworkProcess/cache/NetworkCache
        NetworkProcess/glib/DNSCache
        NetworkProcess/storage/CacheStorageCache
        NetworkProcess/storage/CacheStorageRegistry
        NetworkProcess/storage/CacheStorageMemoryStore
        NetworkProcess/storage/CacheStorageDiskStore
        NetworkProcess/storage/CacheStorageRecord
        NetworkProcess/storage/CacheStorageManager
        UIProcess/WebBackForwardCacheEntry
        UIProcess/WebFramePolicyListenerProxy
        UIProcess/WebFrameProxy
        UIProcess/WebBackForwardList
        UIProcess/API/APIFrameInfo
        UIProcess/API/APINavigation
        UIProcess/API/APIPageConfiguration
        Shared/WebBackForwardListItem
        DerivedSources/NetworkProcess/ServiceWorker/WebSWServerToContextConnectionMessageReceiver
        NetworkProcess/NetworkResourceLoadMap
        NetworkProcess/NetworkActivityTracker
        NetworkProcess/NetworkSession
        NetworkProcess/NetworkOriginAccessPatterns
        NetworkProcess/NetworkBroadcastChannelRegistry
        NetworkProcess/NetworkProcessPlatformStrategies
        NetworkProcess/NetworkResourceLoader
        NetworkProcess/storage/NetworkStorageManager
        NetworkProcess/Cookies/WebCookieManager
        NetworkProcess/Downloads/DownloadManager
        NetworkProcess/soup/NetworkProcessSoup
        NetworkProcess/ServiceWorker/WebSWServerToContextConnection
        NetworkProcess/Authentication/AuthenticationManager
        UIProcess/WebProcessCache
        UIProcess/WebGeolocationManagerProxy
        UIProcess/WebPageGroup
        UIProcess/AuxiliaryProcessProxy
        UIProcess/LegacyGlobalSettings
        UIProcess/VisitedLinkStore
        UIProcess/ProcessAssertion
        UIProcess/WebProcessProxy
        UIProcess/WebBackForwardCache
        UIProcess/Notifications/WebNotificationManagerProxy
        UIProcess/Network/NetworkProcessProxy
        UIProcess/API/APIProcessPoolConfiguration
        DerivedSources/NetworkProcess/NetworkProcessMessageReceiver
        DerivedSources/NetworkProcess/NetworkConnectionToWebProcessMessageReceiver
        DerivedSources/NetworkProcess/ServiceWorker/WebSWServerConnectionMessageReceiver
        UIProcess/WebProcessPool NetworkProcess/NetworkProcess
        NetworkProcess/NetworkConnectionToWebProcess NetworkProcess/ServiceWorker/WebSWServerConnection
        WebProcess/WebPage/WebFrame WebProcess/WebPage/WebURLSchemeHandlerProxy
        Shared/API/APIArray
        Shared/API/APIData
        Shared/API/APIObject
        Shared/JavaScriptEvaluationResult
        Shared/UserData
        Shared/WebHitTestResultData
        Shared/WebImage
        Shared/WebPageGroupData
        UIProcess/WebNavigationState
        WebProcess/FullScreen/WebFullScreenManager
        WebProcess/Geolocation/GeolocationPermissionRequestManager
        WebProcess/InjectedBundle/InjectedBundleScriptWorld
        WebProcess/Inspector/FrameInspectorTarget
        WebProcess/Inspector/PageInspectorTarget
        WebProcess/Inspector/WebInspectorBackend
        WebProcess/Inspector/WebInspectorInterruptDispatcher
        WebProcess/WebCoreSupport/WebColorChooser
        WebProcess/WebCoreSupport/WebDataListSuggestionPicker
        WebProcess/WebCoreSupport/WebDateTimeChooser
        WebProcess/WebCoreSupport/WebPermissionController
        WebProcess/WebPage/WebContextMenu
        WebProcess/WebPage/WebOpenPanelResultListener
        WebProcess/WebPage/WebPageGroupProxy WebProcess/WebPage/WebURLSchemeTaskProxy
        WebProcess/WebPage/wpe/WebPageWPE WebProcess/WebCoreSupport/soup/WebFrameNetworkingContext
        DerivedSources/WebProcess/WebPage/WebFrameMessageReceiver
        DerivedSources/SharedPreferencesForWebProcess UIProcess/Inspector/WebPageDebuggable
        DerivedSources/GeneratedSerializersCommon DerivedSources/GeneratedSerializersUIProcess
        DerivedSources/GeneratedSerializersSharedWebCoreArgumentCodersStorage
        DerivedSources/GeneratedSerializersSharedWebCoreArgumentCodersMedia
        WebProcess/WebPage/FindController WebProcess/WebPage/WebFoundTextRangeController
        Shared/AuxiliaryProcess Shared/WebPreferencesStore DerivedSources/WebPreferencesKeys
        DerivedSources/GeneratedSerializersPlatform DerivedSources/GeneratedSerializersWebProcess
        DerivedSources/GeneratedSerializersSharedWebCoreArgumentCodersNetwork
        DerivedSources/GeneratedSerializersSharedWebCoreArgumentCodersAuth
        DerivedSources/WebProcess/WebProcessMessageReceiver
        DerivedSources/WebProcess/WebPage/DrawingAreaMessageReceiver
        DerivedSources/WebProcess/WebPage/WebPageMessageReceiver DerivedSources/UIProcess/WebPageProxyMessageReceiver
        Platform/IPC/glib/ConnectionGLib
        Shared/API/APIDictionary
        Shared/API/APIURLRequest
        Shared/ContextMenuContextData
        Shared/EditingRange
        Shared/EditorState
        Shared/JSHandleInfo
        Shared/PrintInfo
        Shared/ScriptTrackingPrivacyFilter
        Shared/WebContextMenuItemData
        Shared/WebEvent
        Shared/WebFoundTextRange
        Shared/WebKeyboardEvent
        Shared/WebMouseEvent
        Shared/WebWheelEvent
        Shared/WebsiteData/WebsiteData
        Shared/WebsitePoliciesData
        WebProcess/Automation/WebAutomationSessionProxy
        WebProcess/Databases/WebDatabaseProvider
        WebProcess/GPU/graphics/ImageBufferShareableBitmapBackend
        WebProcess/InjectedBundle/InjectedBundleHitTestResult
        WebProcess/Inspector/BackendResourceDataStore
        WebProcess/Inspector/FrameNetworkAgentProxy
        WebProcess/Inspector/PageAgentProxy
        WebProcess/Inspector/RemoteWebInspectorUI
        WebProcess/Inspector/UIProcessForwardingFrontendChannel
        WebProcess/Inspector/WebInspectorBackendClient
        WebProcess/Inspector/WebInspectorUI
        WebProcess/Model/WebModelPlayerProvider
        WebProcess/Network/NetworkProcessConnection
        WebProcess/Network/WebLoaderStrategy
        WebProcess/Network/WebSocketProvider
        WebProcess/Notifications/NotificationPermissionRequestManager
        WebProcess/Notifications/WebNotificationManager
        WebProcess/Plugins/WebPluginInfoProvider
        WebProcess/Storage/WebSWContextManagerConnection
        WebProcess/Storage/WebServiceWorkerProvider
        WebProcess/Storage/WebSharedWorkerContextManagerConnection
        WebProcess/Storage/WebSharedWorkerProvider
        WebProcess/UserContent/SharedMemoryJSBuffer
        WebProcess/WebCoreSupport/RemoteWebLockRegistry
        WebProcess/WebCoreSupport/WebBadgeClient
        WebProcess/WebCoreSupport/WebContextMenuClient
        WebProcess/WebCoreSupport/WebEditorClient
        WebProcess/WebCoreSupport/wpe/WebEditorClientWPE
        WebProcess/WebPage/soup/WebCookieCacheSoup
        Shared/WebUserContentControllerDataTypes
        DerivedSources/WebPreferencesStoreDefaultsMap
        WebProcess/WebCoreSupport/WebChromeClient
        WebProcess/WebCoreSupport/WebCryptoClient
        WebProcess/WebCoreSupport/WebDiagnosticLoggingClient
        WebProcess/WebCoreSupport/WebDocumentSyncClient
        WebProcess/WebCoreSupport/WebGeolocationClient
        WebProcess/WebCoreSupport/WebLocalFrameLoaderClient
        WebProcess/WebCoreSupport/WebMessagePortChannelProvider
        WebProcess/WebCoreSupport/WebNotificationClient
        WebProcess/WebCoreSupport/WebPerformanceLoggingClient
        WebProcess/WebCoreSupport/WebPlatformStrategies
        WebProcess/WebCoreSupport/WebPopupMenu
        WebProcess/WebCoreSupport/WebProgressTrackerClient
        WebProcess/WebCoreSupport/WebRemoteFrameClient
        WebProcess/WebCoreSupport/WebResourceLoadObserver
        WebProcess/WebCoreSupport/WebSpeechRecognitionConnection
        WebProcess/WebCoreSupport/WebStorageConnection
        WebProcess/WebPage/DrawingArea
        WebProcess/WebPage/PageBanner
        WebProcess/WebPage/VisitedLinkTableController
        WebProcess/WebPage/WebBackForwardListProxy
        WebProcess/WebPage/WebCookieJar
        WebProcess/WebPage/WebHistoryItemClient
        WebProcess/WebPage/WebPageTesting
        WebProcess/WebPage/WebUndoStep
        WebProcess/WebStorage/WebStorageNamespaceProvider
        Shared/DebuggableInfoData
        Shared/SharedStringHashStore Shared/SharedStringHashTable
        NetworkProcess/ServiceWorker/WebSWOriginStore
        Shared/SharedStringHashTableReadOnly
        Shared/WebPopupItem
        WebProcess/Automation/WebAutomationDOMWindowObserver
        WebProcess/Cache/WebCacheStorageProvider
        WebProcess/Databases/IndexedDB/WebIDBConnectionToServer
        WebProcess/InjectedBundle/DOM/InjectedBundleNodeHandle
        WebProcess/Network/WebResourceLoader
        WebProcess/Network/WebSocketChannel
        WebProcess/Network/WebSocketChannelManager
        WebProcess/Network/WebTransportSession
        WebProcess/Storage/WebSWClientConnection
        WebProcess/Storage/WebSharedWorkerObjectConnection
        WebProcess/WebCoreSupport/WebBroadcastChannelRegistry
        WebProcess/WebCoreSupport/WebFileSystemStorageConnection
        WebProcess/WebCoreSupport/WebFrameLoaderClient
        WebProcess/WebCoreSupport/WebPasteboardOverrides
        WebProcess/WebCoreSupport/WebSearchPopupMenu
        WebProcess/WebCoreSupport/WebWorkerClient
        WebProcess/WebPage/WebCookieCache
        WebProcess/WebStorage/StorageAreaMap
        WebProcess/WebStorage/StorageNamespaceImpl
        DerivedSources/WebPageUpdatePreferences
        DerivedSources/AutomationProtocolObjects
        DerivedSources/Shared/AuxiliaryProcessMessageReceiver
        DerivedSources/WebProcess/Automation/WebAutomationSessionProxyMessageReceiver
        DerivedSources/WebProcess/FullScreen/WebFullScreenManagerMessageReceiver
        DerivedSources/WebProcess/Geolocation/WebGeolocationManagerMessageReceiver
        DerivedSources/WebProcess/Inspector/RemoteWebInspectorUIMessageReceiver
        DerivedSources/WebProcess/Inspector/WebInspectorBackendMessageReceiver
        DerivedSources/WebProcess/Inspector/WebInspectorUIMessageReceiver
        DerivedSources/WebProcess/Network/NetworkProcessConnectionMessageReceiver
        DerivedSources/WebProcess/Network/WebSocketChannelMessageReceiver
        DerivedSources/WebProcess/Network/WebTransportSessionMessageReceiver
        DerivedSources/WebProcess/Notifications/WebNotificationManagerMessageReceiver
        DerivedSources/WebProcess/Storage/WebSWClientConnectionMessageReceiver
        DerivedSources/WebProcess/Storage/WebSWContextManagerConnectionMessageReceiver
        DerivedSources/WebProcess/Storage/WebSharedWorkerContextManagerConnectionMessageReceiver
        DerivedSources/WebProcess/Storage/WebSharedWorkerObjectConnectionMessageReceiver
        DerivedSources/WebProcess/UserContent/WebUserContentControllerMessageReceiver
        DerivedSources/WebProcess/WebCoreSupport/RemoteWebLockRegistryMessageReceiver
        DerivedSources/WebProcess/WebCoreSupport/WebPermissionControllerMessageReceiver
        DerivedSources/WebProcess/WebCoreSupport/WebScreenOrientationManagerMessageReceiver
        DerivedSources/WebProcess/WebCoreSupport/WebSpeechRecognitionConnectionMessageReceiver
        DerivedSources/WebProcess/WebPage/EventDispatcherMessageReceiver
        DerivedSources/WebProcess/WebPage/VisitedLinkTableControllerMessageReceiver
        DerivedSources/WebProcess/WebPage/WebPageTestingMessageReceiver
        DerivedSources/WebProcess/WebStorage/StorageAreaMapMessageReceiver
        Shared/SessionState
        DerivedSources/WebProcess/Databases/IndexedDB/WebIDBConnectionToServerMessageReceiver
        DerivedSources/WebProcess/Network/WebResourceLoaderMessageReceiver
        DerivedSources/WebProcess/WebCoreSupport/WebBroadcastChannelRegistryMessageReceiver
        DerivedSources/WebProcess/WebCoreSupport/WebFileSystemStorageConnectionMessageReceiver
        Shared/WebKit2Initialize
        Shared/WebEventModifier
        Shared/WebErrors Shared/API/APIError Shared/CacheModel
        Platform/IPC/SharedBufferReference Shared/WebFindOptions Shared/WebsiteAutoplayPolicy
        Shared/WebEventConversion WebProcess/WebCoreSupport/SessionStateConversion
        WebProcess/Network/WebResourceInterceptController WebProcess/WebPage/FindIndicator
        WebProcess/InjectedBundle/InjectedBundle
        WebProcess/WebCoreSupport/ShareableBitmapUtilities
        WebProcess/Storage/RemoteWorkerFrameLoaderClient
        WebProcess/Storage/WebServiceWorkerFetchTaskClient
        WebProcess/WebStorage/StorageAreaImpl
        WebProcess/Cache/WebCacheStorageConnection
        WebProcess/Storage/WebSWOriginTable
        NetworkProcess/NetworkResourceLoadParameters
        WebProcess/FileAPI/BlobRegistryProxy
        WebProcess/GPU/media/WebMediaStrategy
        Platform/IPC/Connection Platform/IPC/MessageSender
        Platform/IPC/MessageReceiverMap Platform/IPC/MessageReceiveQueueMap Platform/IPC/MessageLog
        Platform/IPC/TransferString Platform/IPC/FormDataReference Shared/glib/ArgumentCodersGLib
        WebProcess/WebPage/EventDispatcher WebProcess/Geolocation/WebGeolocationManager
        WebProcess/WebCoreSupport/WebScreenOrientationManager WebProcess/WebCoreSupport/WebUserMediaClient
        WebProcess/UserContent/WebUserContentController UIProcess/WebPreferences Shared/WebPreferencesDefaultValues
        DerivedSources/WebProcess/Inspector/WebInspectorInterruptDispatcherMessageReceiver
        DerivedSources/UIProcess/WebProcessPoolMessageReceiver
        Platform/IPC/Encoder Platform/IPC/Decoder Platform/IPC/ArgumentCoders
        Platform/IPC/unix/ArgumentCodersUnix DerivedSources/MessageNames
        DerivedSources/WebKitPlatformGeneratedSerializers
        WPEPlatform/wpe/WPEView WPEPlatform/wpe/headless/WPEViewHeadless
        WPEPlatform/wpe/WPEEvent WPEPlatform/wpe/WPEKeyUnicode WPEPlatform/wpe/WPERectangle
        WPEPlatform/wpe/WPEBuffer WPEPlatform/wpe/WPEBufferSHM
    '''
}
includes = [api, api / 'wpe', platform, wpe, inc, out / 'glib', out / 'glib/glib',
            out / 'glib/gmodule', out / 'soup', source / 'WebCore/platform/graphics/cairo',
            source / 'WebCore/platform/network/soup']
includes += [source / 'WebKit' / name for name in (
    'Shared/soup', 'Shared/libwpe', 'Shared/glib', 'Platform/generic', 'Platform/IPC/unix')]
# Unix attachment declarations let WebKit compile its message codecs. The
# guest test uses only value arguments. No socket transport is assumed.
extra = ['-DUSE_UNIX_DOMAIN_SOCKETS=1', '-DUSE_SOUP=1', '-DUSE_GLIB=1', '-DENABLE_2022_GLIB_API=1']
extra += ['-I' + str(path) for path in includes]
page = (ROOT / 'tests/pages/tideline.html').read_bytes()
write(inc / 'WyzarTestPage.h', b'#pragma once\nstatic constexpr unsigned char tidelinePage[] = {\n'
      + b',\n'.join(b','.join(str(x).encode() for x in page[i:i+24]) for i in range(0, len(page), 24))
      + b'\n};\n')
rules = ['.DELETE_ON_ERROR:', '.PHONY: all', 'all:']
objects = []
core_objects = []
for kind, paths in units.items():
    cmake = build / 'Source' / kind / 'CMakeFiles' / (kind + '.dir/flags.make')
    options = [line.split(' = ', 1)[1] for line in cmake.read_text().splitlines()
               if line.startswith(('CXX_DEFINES = ', 'CXX_INCLUDES = ', 'CXX_FLAGS = '))]
    if len(options) != 3:
        raise SystemExit(f'Cannot read target flags from {cmake}')
    command = shlex.join([str(compiler)]) + ' ' + ' '.join(options) + ' ' + shlex.join(extra)
    write(obj / (kind + '.flags'), command.encode())
    sources = [(build if path.startswith('DerivedSources/') else source) / kind / (path + '.cpp')
               for path in paths.split()]
    sources.append(ROOT / 'tests' / ('browser_webcore.cpp' if kind == 'WebCore' else 'browser_webkit_ipc.cpp'))
    if kind == 'WebCore':
        sources.append(ROOT / 'tests/browser_webcore_document.cpp')
        sources.append(PORT / 'FontWyzar.cpp')
    if kind == 'WebKit':
        # The generated serializer has no Cairo coders for the two
        # alternatives of FontPlatformData::IPCData. Keep upstream intact.
        shared = build / 'WebKit/DerivedSources/GeneratedSerializersShared.cpp'
        wrapper = obj / 'SharedCairo.cpp'
        write(wrapper, ('#include "config.h"\n' + f'#include "{PORT}/FontIPC.h"\n#include "{shared}"\n').encode())
        sources.append(wrapper)
        network = build / 'WebKit/DerivedSources/GeneratedSerializersNetworkProcess.cpp'
        wrapper = obj / 'NetworkSoup.cpp'
        write(wrapper, ('#include "config.h"\n' + f'#include "{PORT}/ProxyIPC.h"\n#include "{network}"\n').encode())
        sources.append(wrapper)
        sources.append(PORT / 'WebPageWyzar.cpp')
        sources.append(PORT / 'RendererCookies.cpp')
        # JSC already provides URL::hostIsIPAddress. Retain GLib's URI
        # conversions without defining that common method twice.
        url_glib = (source / 'WTF/wtf/glib/URLGLib.cpp').read_text()
        start = url_glib.index('bool URL::hostIsIPAddress(')
        end = url_glib.index('} // namespace WTF', start)
        write(obj / 'NetworkURL.cpp', (url_glib[:start] + url_glib[end:]).replace(
            '#include "URL.h"', '#include <wtf/URL.h>').encode())
        sources.append(obj / 'NetworkURL.cpp')
        sources.append(PORT / 'ProcessHost.cpp')
        # Wyzar uses WTF's generic loop. Dispatch each socket's private
        # GLib context on its owning loop without draining unrelated sources.
        monitor = source / 'WTF/wtf/glib/GSocketMonitor.cpp'
        attachment = 'g_source_attach(m_source.get(), runLoop.mainContext());'
        code = monitor.read_text()
        if code.count(attachment) != 1:
            raise SystemExit('Unexpected GSocketMonitor attachment')
        wrapper = obj / 'SocketMonitorWyzar.cpp'
        code = code.replace('#include "GSocketMonitor.h"', '#include <wtf/glib/GSocketMonitor.h>')
        code = code.replace('namespace WTF {', '''namespace WTF {
static void scheduleSocketCheck(RunLoop& loop, GRefPtr<GMainContext> context, GRefPtr<GSource> source)
{
    loop.dispatchAfter(Seconds::fromMilliseconds(10), [&loop, context, source] {
        if (g_source_is_destroyed(source.get()))
            return;
        g_main_context_iteration(context.get(), false);
        if (!g_source_is_destroyed(source.get()))
            scheduleSocketCheck(loop, context, source);
    });
}
''', 1)
        write(wrapper, code.replace(attachment, '''auto context = adoptGRef(g_main_context_new());
    g_source_attach(m_source.get(), context.get());
    scheduleSocketCheck(runLoop, context, m_source);''').encode())
        sources.append(wrapper)
    for path in sources:
        target = path.stem + '.o'
        if target in objects:
            raise SystemExit(f'Duplicate target: {target}')
        objects.append(target)
        if kind == "WebCore":
            core_objects.append(target)
        test_includes = ' -iquote ' + shlex.quote(str(ROOT)) if path.parent == ROOT / 'tests' else ''
        if kind == 'WebKit':
            for directory in ('WebKit/WebProcess/WebCoreSupport/soup', 'WebCore/platform/network',
                              'WebKit/WebProcess/InjectedBundle/API/glib'):
                test_includes += ' -iquote ' + shlex.quote(str(source / directory))
        if kind == 'WebKit' and (path.is_relative_to(source / 'WebKit/UIProcess') or
                                 path.is_relative_to(source / 'WebKit/NetworkProcess') or
                                 path.is_relative_to(build / 'WebKit/DerivedSources/NetworkProcess')):
            for subdir in ('Platform/classifier', 'NetworkProcess/soup', 'NetworkProcess/glib'):
                test_includes += ' -I' + shlex.quote(str(source / 'WebKit' / subdir))
        if path.stem in ('NetworkSession', 'NetworkProcessSoup'):
            test_includes += ' -include ' + shlex.quote(str(out / 'soup/libsoup/soup-websocket.h'))
        if path.stem in ('NetworkSessionSoup', 'SoupNetworkSession', 'NetworkStorageSessionSoup'):
            for header in ['soup.h', 'soup-cookie-jar.h', 'soup-websocket.h'] + service_headers:
                test_includes += ' -include ' + shlex.quote(str(out / 'soup/libsoup' / Path(header).name))
        if path.stem == 'NetworkProcessMessageReceiver':
            test_includes += ' -include config.h -include ' + shlex.quote(str(PORT / 'ProxyIPC.h'))
        rules.extend([f'all: {target}', f'{target}: {path} {kind}.flags',
                      '\t@echo Compiling $@',
                      f'\t@{command}{test_includes} -MD -MP -c "$<" -o "$@"'])
rules.append('-include ' + ' '.join(name[:-2] + '.d' for name in objects))
write(obj / 'port.mk', ('\n'.join(rules) + '\n').encode())
run('make', '-C', obj, '--no-print-directory', '-j' + jobs, '-f', 'port.mk', 'all')
# Share WebCore's DOM prefix only among the document dependencies. The
# entry points above still have to declare their own includes.
more = out / 'more'
more.mkdir(exist_ok=True)
write(more / 'prefix.h', (PORT / 'DocumentPrefix.h').read_bytes())
command = (obj / 'WebCore.flags').read_text()
rules = ['.DELETE_ON_ERROR:', '.PHONY: all', 'all:', 'dom.pch: prefix.h ../obj/WebCore.flags',
         '\t@echo Precompiling WebCore DOM headers',
         f'\t@{command} -MD -MP -MF dom.d -MT dom.pch -x c++-header "$<" -o "$@"']
# The cookie-free worker and the network service have different storage implementations.
manifest = {name: obj / name for name in objects if name not in ('NetworkStorageSessionSoup.o', 'CookieSoup.o', 'URLSoup.o', 'NetworkURL.o')}
deps = ['dom.d']
document_sources = [ROOT / 'tests/browser_webcore_preview.cpp']
for line in (PORT / 'DocumentSources.txt').read_text().splitlines():
    name = line.partition('#')[0].strip()
    if not name:
        continue
    path = (build if name.startswith('DerivedSources/') else source) / 'WebCore' / name
    if name == 'page/LocalDOMWindow.cpp':
        # The guest supplies an isolated StorageArea for its single main
        # document. All other windows retain WebCore's normal checks.
        code = path.read_text()
        for area in ('Local', 'Session'):
            anchor = f'    if (document->canAccessResource(ScriptExecutionContext::ResourceType::{area}Storage)'
            if code.count(anchor) != 1:
                raise SystemExit('Unexpected WebCore storage accessor')
            member = 'm_' + area.lower() + 'Storage'
            code = code.replace(anchor, f"""    extern RefPtr<StorageArea> wyzarStorageArea(Document&, bool) __attribute__((weak));
    if (auto area = wyzarStorageArea ? wyzarStorageArea(*document, {str(area == 'Local').lower()}) : nullptr) {{
        if (!{member})
            {member} = Storage::create(*this, area.releaseNonNull());
        return {member}.get();
    }}
""" + anchor)
        path = more / 'LocalDOMWindow.cpp'
        write(path, code.encode())
    document_sources.append(path)
for path in document_sources:
    target = path.stem + '.o'
    if target in manifest:
        raise SystemExit(f'Duplicate target: {target}')
    manifest[target] = more / target
    core_objects.append(target)
    deps.append(path.stem + '.d')
    rules.extend([f'all: {target}', f'{target}: {path} dom.pch',
                  '\t@echo Compiling $@',
                  f'\t@{command} -include-pch dom.pch -MD -MP -c "$<" -o "$@"'])
rules.append('-include ' + ' '.join(deps))
write(more / 'document.mk', ('\n'.join(rules) + '\n').encode())
run('make', '-C', more, '--no-print-directory', '-j' + jobs, '-f', 'document.mk', 'all')
# WebKit and WebCore both have an EventDispatcher. Only WebCore objects
# replace entries in the WebCore unity groups.
write(out / 'webcore-units.txt', ('\n'.join(core_objects) + '\n').encode())
# Explicit manifest. Never pick up stale objects from experiments.
network = dict(manifest)
network.pop('RendererCookies.o')
for name in ('NetworkStorageSessionSoup.o', 'CookieSoup.o', 'URLSoup.o', 'NetworkURL.o'):
    network[name] = obj / name
for unit in (*cookie_units, 'CookiePolicy', 'gdate'):
    if unit == 'soup-misc':
        continue  # Must precede the reduced libnetwork archive.
    network[unit] = cookies / (unit + '.o')
write(out / 'network.rsp', ('\n'.join(map(str, network.values())) + '\n').encode())
write(out / 'objects.rsp', ('\n'.join(map(str, manifest.values())) + '\n').encode())
print(f'Built {len(manifest)-5} upstream units, the font port and four test units. See webkit-webcore-link-report for link status.')
