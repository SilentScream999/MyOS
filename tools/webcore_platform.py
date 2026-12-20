"""Platform source selection for the disposable Wyzar WebCore guest."""
import re
from pathlib import Path


def omit_function(text, signature, indent='    '):
    start = text.index('\n' + indent + signature)
    end = text.index('\n' + indent + '}', start) + len(indent) + 2
    return text[:start] + text[end:]


def digest_only_clone(text):
    # No platform key storage or key import in the offline profile. Keep
    # the wire format unchanged and reject a CryptoKey in either direction.
    text = re.sub(r'#include "CryptoKey\w+\.h"', '', text)
    text = text.replace('#include "JSCryptoKey.h"', '#include "CryptoKey.h"\n#include "JSCryptoKey.h"')
    for sig in ('static Vector<uint8_t> serializeCryptoKey(', 'void write(CryptoKeyOKP::NamedCurve',
                'void write(CryptoKeyRSAComponents::Type', 'void write(const CryptoKeyRSAComponents&',
                'void write(const CryptoKey*', 'bool NODELETE read(CryptoKeyOKP::NamedCurve',
                'bool readHMACKey(', 'bool readAESKey(', 'bool readRSAKey(', 'bool readECKey(',
                'bool readOKPKey(', 'bool readRawKey(', 'bool readCryptoKey('):
        text = omit_function(text, sig)
    text = omit_function(text, 'Vector<uint8_t> SerializedScriptValue::serializeCryptoKey(', '')
    start = text.index('            write(CryptoKeyTag);')
    end = text.index('\n        }', start)
    text = text[:start] + '''            code = SerializationReturnCode::DataCloneError;
            return true;''' + text[end:]
    start = text.index('        case CryptoKeyTag: {')
    end = text.index('        case DOMPointReadOnlyTag:', start)
    return text[:start] + '''        case CryptoKeyTag:
            fail();
            return JSValue();
''' + text[end:]


def build_platform(source, unit):
    def add(name, transform=None):
        path = source / (name + '.cpp')
        text = transform(path.read_text()) if transform else f'#include "{path}"\n'
        unit('native-' + path.stem, text, 'guest')

    unit('native-ClockGeneric', f'#include "{source}/PAL/pal/system/ClockGeneric.cpp"\n', 'guest')
    add('bindings/js/SerializedScriptValue', digest_only_clone)
    add('crypto/CryptoKey', lambda s: omit_function(
        re.sub(r'#include "CryptoKey\w+\.h"', '', s), 'RefPtr<CryptoKey> CryptoKey::create(', ''))
    for name in (
        'crypto/CryptoAlgorithm', 'crypto/CryptoAlgorithmRegistry', 'crypto/CryptoAlgorithmTZoneImpls',
        'crypto/SubtleCrypto', 'crypto/algorithms/CryptoAlgorithmSHA1',
        'crypto/algorithms/CryptoAlgorithmSHA256', 'crypto/algorithms/CryptoAlgorithmSHA384',
        'crypto/algorithms/CryptoAlgorithmSHA512',
        'accessibility/playstation/AccessibilityObjectPlayStation',
        'platform/network/soup/ResourceErrorSoup', 'platform/image-decoders/ScalableImageDecoderFrame',
        'platform/image-decoders/cairo/ImageBackingStoreCairo',
        'platform/graphics/glib/IconGLib', 'platform/playstation/ScrollbarThemePlayStation',
    ):
        add(name)

    # The release's portable AX wrappers normally forward to a console
    # ChromeClient. Send the guest's notification stream to its own observer.
    def accessibility(text):
        text = text.replace('|| !!object.document()', '|| !object.document()')
        text = text.replace('    ChromeClient& client = document()->frame()->page()->chrome().client();\n', '')
        text = text.replace('client.postAccessibilityNotification(*protectedObject, notification);',
                            'if (protectedObject) wyzarAXEvent(1, static_cast<unsigned>(notification));')
        text = text.replace('client.postAccessibilityNodeTextChangeNotification(object, textChange, offset, text);',
                            'wyzarAXEvent(2, static_cast<unsigned>(textChange));')
        text = text.replace('client.postAccessibilityFrameLoadingEventNotification(object.get(), loadingEvent);',
                            'wyzarAXEvent(3, static_cast<unsigned>(loadingEvent));')
        return 'extern "C" void wyzarAXEvent(unsigned, unsigned);\n' + text
    add('accessibility/playstation/AXObjectCachePlayStation', accessibility)
    unit('native-FileSystem', sandbox_fs((source.parent / 'WTF/wtf/FileSystem.cpp').read_text()), 'guest')
    # No TLS connections in this worker. Preserve error flags on copy, but
    # don't instantiate a GIO TLS backend or transfer any private material.
    def offline_certificate(text):
        start = text.index('    if (!m_certificate)', text.index('CertificateInfo::isolatedCopy'))
        end = text.index('\n}', start)
        return text[:start] + '    return CertificateInfo(nullptr, m_tlsErrors);' + text[end:]
    add('platform/network/soup/CertificateInfoSoup', offline_certificate)

    def png_only(text):
        text = re.sub(r'#include "\w+ImageDecoder.h"', lambda m: m[0] if 'Scalable' in m[0] else '', text)
        start = text.index('namespace {')
        return text[:start] + text[text.index('bool ScalableImageDecoder::frameIsCompleteAtIndex', start):]
    add('platform/image-decoders/ScalableImageDecoder', png_only)

    # The guest libpng is configured for fixed-point gamma.
    png = (source / 'platform/image-decoders/png/PNGImageDecoder.cpp').read_text()
    png = png.replace('double gamma;', 'png_fixed_point gamma;')
    for name in ('png_get_gAMA', 'png_set_gAMA', 'png_set_gamma'):
        png = png.replace(name + '(', name + '_fixed(')
    for name, value in [('cMaxGamma', 2147483000), ('cDefaultGamma', 220000), ('cInverseGamma', 45455)]:
        png = re.sub(r'const double ' + name + r' = [0-9.]+;', f'constexpr png_fixed_point {name} = {value};', png)
    png = png.replace('static_cast<int>(gamma * 100000)', 'gamma')
    unit('native-PNGImageDecoder', png, 'png')
    root = Path(__file__).resolve().parents[1]
    port = root / 'user/browser/webcore'
    check = root / 'tests/browser_webcore_platform.cpp'
    unit("native-platform-check", f'#include "{check}"\n', "guest")
    profiles = {'GuestMemory': 'digest', 'GuestCrypto': 'digest', 'GuestImages': 'png', 'GuestPage': 'png', 'GuestMedia': 'png'}
    for path in sorted(port.glob('Guest*.cpp')):
        unit('native-' + path.stem, f'#include "{path}"\n', profiles.get(path.stem, 'guest'))


def sandbox_fs(text):
    # This content process has no mounted directories. Use its libc for
    # metadata and keep all lexical path operations independent of the host.
    replacements = {
        'fileTypePotentiallyFollowingSymLinks': '''    struct stat info { };
    if (stat(fileSystemRepresentation(path).data(), &info))
        return std::nullopt;
    return S_ISDIR(info.st_mode) ? FileType::Directory : FileType::Regular;''',
        'fileSize': '''    struct stat info { };
    if (stat(fileSystemRepresentation(path).data(), &info) || !S_ISREG(info.st_mode))
        return std::nullopt;
    return info.st_size;''',
        'fileModificationTime': '''    struct stat info { };
    if (stat(fileSystemRepresentation(path).data(), &info))
        return std::nullopt;
    return WallTime::fromRawSeconds(info.st_mtime);''',
        'isHiddenFile': "    return pathFileName(path).startsWith('.');",
        'fileExists': '    return fileType(path).has_value();',
        'deleteFile': '    errno = EACCES;\n    return false;',
        'makeAllDirectories': '    errno = EACCES;\n    return false;',
        'listDirectory': '    errno = EACCES;\n    return { };',
        'traverseDirectory': '    errno = EACCES;',
        'pathFileName': '''    auto slash = path.reverseFind('/');
    return slash == notFound ? path : path.substring(slash + 1);''',
        'parentPath': '''    if (path.isEmpty()) return path;
    auto end = path.length();
    while (end > 1 && path[end-1] == '/') --end;
    if (end < path.length()) return path.left(end);
    auto slash = path.reverseFind('/');
    if (slash == notFound) return { };
    while (slash && path[slash-1] == '/') --slash;
    return path.left(std::max<size_t>(1, slash));''',
        'pathByAppendingComponent': '''    if (path.isEmpty() || component.startsWith('/')) return component.toString();
    if (path.endsWith('/')) return makeString(path, component);
    return makeString(path, '/', component);''',
        'pathByAppendingComponents': '''    auto joined = path.toString();
    for (auto component : components)
        joined = pathByAppendingComponent(joined, component);
    return joined;''',
    }
    for name, body in replacements.items():
        pattern = r'(^[^\n]+ ' + name + r'\([^\n]*\)\n\{\n).*?^\}'
        text, count = re.subn(pattern, lambda m: m[1] + body + '\n}', text, flags=re.M | re.S)
        if count != 1:
            raise ValueError(f'Unexpected filesystem entry point {name}')
    return text
