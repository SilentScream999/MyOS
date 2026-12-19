# ICU4C 77.1

Source subset from [Unicode ICU 77.1](https://github.com/unicode-org/icu/releases/download/release-77-1/icu4c-77_1-src.tgz).
Archive SHA-256 `588e431f77327c39031ffbb8843c0e3bc122c211374485fa87dc5f3faff24061`.
See [LICENSE](LICENSE) and the notices in the individual source files.

WyzarOS builds selected common translation units for UTF-8 and UTF-16
conversion, case properties and the Unicode bidirectional algorithm. The
required data tables are embedded in these sources. Only the headers used
by these units and the browser are included. See `user/browser/foundation.mk`
for the configuration. External data files, legacy converters, normalization,
break iteration, regular expressions, transliteration, collation and formatting
are outside this configuration. GLib handles the normalization probe.

On 2026-12-18 WebKit added the required ICU 77.1 declarations from
source/common/unicode and source/i18n/unicode/ucsdet.h. The static
guest still links only the existing ICU common subset. IDNA conversion,
character-set detection and ICU break iteration remain unavailable.

The separate `webkit-jsc-icu` development target verifies the same source
archive by SHA-256 and builds common and i18n with Clang 20, emulated TLS
and embedded little-endian ICU data. The archive stays in JSC_BUILD.
The JSC QEMU fixture supplies a smaller data symbol before linking the
archive. This keeps shared tables and English and root locale resources
while omitting converters, dictionaries and most other locales. The
packaged reader continues to use the subset above. See the [interpreter
build](../../docs/BROWSER.md#source-built-javascriptcore).
