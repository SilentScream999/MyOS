# WPE WebKit 2.54.5 for the Wyzar reader

This is a source subset of the [WPE release archive](https://wpewebkit.org/releases/wpewebkit-2.54.5.tar.xz)
imported on 2026-12-18. The archive SHA-256 is
`f9b8bad19d2873a5a433b2d69877319ad1d910cb10fce7d35e2ae8ac42f6f77c`
([upstream checksums](https://wpewebkit.org/releases/wpewebkit-2.54.5.tar.xz.sums)).
The directory follows the archive's Source tree. Each source retains its license.
See WebCore/LICENSE-APPLE, WebCore/LICENSE-LGPL-2, WebCore/LICENSE-LGPL-2.1,
JavaScriptCore/COPYING.LIB and the notices in WTF. The binary package
includes data/webkit-notices.txt.

## Build and relink

Use a matching WyzarOS source checkout. Follow [the build instructions](../../docs/BROWSER.md)
to install the compiler locally. Edit the sources here, then run `make -j6 webkit`
to compile the static library and adapter objects. Run `make -j6 browser-image`
to relink the executable and package a separate image. Use a fresh build
directory when removing or renaming library sources. No upstream build,
download or host WebKit installation is needed for normal builds.

The [build rules](../../user/browser/webkit.mk) use C++23, compiler-emulated
TLS and system malloc backed by the Wyzar browser heap. The target disables
JIT, WebAssembly, exceptions, RTTI and SIMDUTF's optional x86 implementations.
The ELF link keeps only referenced sections. Upstream headers expose more
interfaces than the selected objects can supply. This is a static reader
library with no public WPE WebKit API.

## Port changes

* PlatformOS.h recognizes the Wyzar target separately from Linux. The
  compiler still consumes selected GNU declarations. The target links
  without a Linux dynamic loader, C library or C++ runtime library.
* AtomStringImpl.cpp uses a thread-local AtomStringTable with Wyzar worker
  destructors for the reader. The JavaScriptCore guest builds this file with
  WYZAR_JSC_ATOM_TABLE so registration and removal use the current WTF
  thread's atom table, including when the VM selects its own table.
* URLParser.cpp, URLParser.h and URL.cpp reject hostnames that need the
  unavailable ICU IDNA conversion. The browser also checks the resolved
  authority and link syntax against its HTTPS transport.
* HTMLToken.h includes the string view dependency directly. HTMLTokenizer
  omits the generated HTMLNames-dependent AtomString state selector.
  [The adapter](../../user/browser/webcore.cpp) supplies parser options and
  chooses the tokenizer's data states with scripting disabled. A 257th
  attribute stops parsing to bound the per-tag buffer.
* Derived/WebCore and Derived/JavaScriptCore contain forwarding headers
  for a flat public include layout. WTF/config.h provides shared
  low-level configuration. The library only needs ICU common data.
* JavaScriptCore's lexer and Yarr syntax checker, WebCore geometry, the CSS
  keyword table and WebKit cache policy are compiled for the [guest probe](../../tests/browser_webkit.cpp).
  Lexer.cpp compiles in full. The probe only links isolated lexer operations,
  including whitespace classification and escape handling. Full JS token
  streams need VM-backed identifiers and strings. The production reader
  uses the HTML and CSS tokenizers in webcontent and URL code in the UI.
* CSSTokenizer omits inspector observers. CSSParserIdioms and CSSParserToken
  retain lexical operations and dimension units, omitting the dependency on
  generated style properties, serialization and full CSS values. FastFloat
  supplies numeric parsing. Wyzar provides its own tree, cascade and text
  layout. CSSParserTokenRange.cpp from the same release supplies block and
  component consumption. The port omits stylesheet editability and token
  serialization. The packaged child links the JSC interpreter. The
  [QuickJS](../quickjs/WYZAR.md) comparison profile shares the reader.
  Neither build launches the upstream WebProcess.

The separate [VM build](../../user/browser/jsc.mk) uses the same release's
JavaScriptCore/runtime/VM.cpp and its header dependencies. Forwarding
headers in Derived/JavaScriptCore mirror the upstream include layout.
The VM object stays outside the reader archive and guest image.
The optional webkit-runtime target compiles additional files directly from
the full release. See [the runtime instructions](../../docs/BROWSER.md#runtime-build-and-upstream-comparison)
for generation steps, host comparison tests and guest link status.

The guest also compiles WebCore SpaceSplitString, BoxGeometry and LayoutRect. WebKit's
IPC Encoder and Decoder are adapted to the native data-only channel.
MessageNames.h defines private load, layout, click and timer messages. The port omits
testing wrappers and logging, rejects flags and synchronous messages, and
carries no handles. This subset cannot speak to a stock WebKit WebProcess.
The JavaScriptCore C API headers also support the optional host tests
and the target adapter compile check.

The [interpreter build](../../docs/BROWSER.md#source-built-javascriptcore)
copies the release into JSC_BUILD, applies the Wyzar platform and URL
files and selects generic memory pressure handling. It omits URLHelpers
and MemoryFootprintGeneric. The VM runs in host tests, a dedicated Wyzar QEMU
fixture and the browser image. The [guest build](../../tools/build_jsc_guest.py) compiles private
copies of ThreadingPOSIX, Signals, CurrentTime and CPUTimePOSIX with
cooperative stack suspension and monotonic time support. These objects
link into the JSC child and the guest fixture.

## Generated data

`python3 tools/import_webcore_names.py /path/to/wpewebkit-2.54.5/Source`
refreshes AtomHTMLToken, attribute and qualified name support, formatting
constraints and the generated tag, node, namespace and attribute tables.
It runs the release's Perl make_names.pl for HTML, SVG, MathML, XLink,
XML and XMLNS. QualifiedName uses a thread-local cache in the reader
because the guest lacks WebCore ThreadGlobalData.


The twelve generated tables and headers use the same release. To compare
them against a fresh generation, run this from the WyzarOS root. This
optional check uses Python 3, Perl, Ruby 3 with YAML and ERB, and gperf 3.1.
The generators require the full release's Unicode data, JavaScript
builtins, CSS inputs and preference templates.

```sh
python3 tools/generate_webkit_tables.py /path/to/wpewebkit-2.54.5/Source --check
```

Omit `--check` to regenerate the files in Derived. Keep the source tree
and tools pinned when updating tables. CSSPropertyNames retains the generated property IDs and gperf lookup
without Settings-dependent functions. The CSS generator uses the base
feature set with no optional platform defines.
