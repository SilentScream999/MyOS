# Browser on dev/browser

## Build and run

Use the normal x86-64 WSL/Linux environment with Clang and C development
headers. On this branch the browser is part of the normal OS build. Install
its separate C++23 build tools once in a fresh checkout. On x86-64 Ubuntu
22.04 WSL with curl and dpkg-deb, run `python3 tools/setup_webkit.py`.
This verifies five pinned package hashes and extracts Clang 20.1.8 and
GNU C++ 14 headers under `.storage-test/browser/toolchain`. No package
installation or sudo is needed. For offline setup use `--cache DIR` with the
five .deb files. An existing extracted toolchain can be selected with
`WK_SDK=/path/to/toolchain/usr` on the make command line.

The WebKit units share a C interface with the existing Clang 14 build.
The original C++ thread adapter still uses GNU C++ 11 headers. The guest
executables are static and use Wyzar's runtime. See [WebKit source and port
notes](../third_party/webkit/WYZAR.md) for the build profile and limits.

For `browser-image`, first follow [Source-built JavaScriptCore](#source-built-javascriptcore).
Keep the same JSC_BUILD and WK_SDK exported. The image always selects JSC.
Other builds select JSC when its support object is available, otherwise
they use QuickJS. Use `BROWSER_JS=quickjs` for a small comparison build.

```sh
make -j6 browser-image
make -j6 test-browser-runtime
python3 tools/browser_audit.py
make -j6 test-browser test-browser-content test-https test-user-memory test-physical-pages test-wiz
python3 tests/qemu_browser_test.py
python3 tests/qemu_browser_session.py
python3 tests/qemu_browser_test.py --public
python3 tests/qemu_tls_test.py
```

The development image is `.storage-test/browser/wyzar-browser.img`. The first
command refreshes only that image. The normal `make iso`, `make run` and
`make usb-image` targets still default to the main disk. Use the dedicated
target on this branch. The browser tests use a separate monitor on localhost
port 45459 and disposable disk snapshots. They use a
UTC virtual clock, confirm it inside the guest and launch `run /bin/browser.wiz`.
The optional public check visits example.org and the W3C historical website,
follows a link, exercises Back, scrolls and closes a tab. It depends on live
content and network access. Captures go in `.storage-test/browser/`.
The session test requires the OpenSSL CLI and relinks the browser with a
temporary test root in a disposable ISO. It checks two GETs on one TLS
connection, cookie scope and deletion, then a third GET on a new connection.
Run the browser QEMU commands sequentially because they share a monitor.
The separate TLS suite uses local ephemeral certificates.

## Using the browser

Launch Browser from Start or use the command above. For HTTPS the system
needs working networking, hardware entropy and [confirmed UTC](SECURE_PLATFORM.md).
A bare hostname defaults to HTTPS. Click a reader link to follow it.

Open **Browser lab** or enter `about:lab` to try a local document without
a network connection. The calculated sum, last paragraph and tab title
come from JavaScript. Click **Add another number** to update the total
from 50 to 84. The color changes again after a timer fires. For small local experiments the address field also
accepts literal HTML after `data:text/html,` (2048 bytes total, no percent
decoding). Only use code you trust. Page links can only navigate to HTTPS.

On HTTPS pages, scripts start disabled. **Run inline JS** reprocesses the
current tab's cached HTML once in a fresh content process. It sends no new
request and grants no permission for later pages. This action is available
for explicit HTML with eligible inline scripts and no detected Content
Security Policy header or meta directive. The reader skips those pages'
scripts entirely because it has no CSP evaluator. Reloading or navigating
discards the previous script state.

| Control | Action |
| --- | --- |
| Ctrl+L | Select the address |
| Enter | Load the edited address |
| Ctrl+T, Ctrl+Tab, Ctrl+W | Open, cycle or close tabs |
| Ctrl+Shift+Tab | Cycle tabs in reverse |
| Tab, Shift+Tab, Enter | Select links and follow the selected link |
| Ctrl+click or Ctrl+Enter on a link | Open in a new tab |
| Toolbar arrows or Alt+Left and Alt+Right | Go back or forward |
| Backspace outside the field | Go back |
| Ctrl+J | Run eligible inline scripts once on the current HTTPS response |
| Ctrl+R, Esc | Reload or stop loading |
| Wheel, arrow keys, Space, Home and End | Scroll the page |

Each of five tabs keeps a parsed document and up to 16 navigation entries
in memory. Back and Forward fetch again. One request can be active across
the tabs. Starting another cancels the previous request. The reader accepts
200 HTML, plain text and standalone PNG, JPEG and static WebP responses with identity or gzip
encoding. Both transferred and decompressed bodies are capped at 512 KiB.
Each image decoder permits up to 1,048,576 pixels and 4096 per dimension.
The reader limits displayed text to 192 KiB, link storage to 96 KiB,
runs to 4096 and layout fragments to 8192. Page text uses UTF-8 and
the bundled Selawik face. Missing glyphs use the font's replacement
glyph. Browser controls and tab captions still use the ASCII system atlas.
Text areas, password entry, external scripts, modules,
external styles, embedded media, inline images beyond alt text, in-page anchors and
form submission are outside this version. Use public documents for testing.
The content child has restricted syscalls. The UI and renderer are ordinary
applications. Account sign-in is unsupported.

## Runtime and mappings

Browser 0.12 requires package ABI 44. The JSC child requires IPC_RESTRICT_PAGE and the QuickJS child requires IPC_RESTRICT_SELF. Applications using IPC messages
should declare ABI 43 and those using surface handoff need ABI 44. The private mapping syscall reserves
a 32 MiB range per address space at 1 TiB, separate from ELF data, stacks,
the existing allocation arena and borrowed GUI surfaces. Mapping sizes
round up to 4 KiB. Pages start zeroed. The kernel requires NX and allows
no user access, read only or read/write. Release returns data frames to the
physical allocator. The 18 page-table frames remain until process exit.
Overlaps with a pre-existing top-level slot fail. There is no fixed-address,
shared, file-backed or executable mapping support. The kernel relies on
one active task per address space.

The user runtime provides up to 15 joinable or detached workers plus the initial thread,
with a 128 KiB initial stack. Runtime-allocated workers default to 256 KiB
plus a 4 KiB guard. The runtime supports stack bounds queries and custom
stack sizes. Caller-supplied stacks require a page-aligned writable private
mapping. The caller owns the mapping and any guard. Workers run cooperatively.
Yield, contended locks, condition waits, sleeps and joins can reschedule.
CPU-bound code must yield explicitly. A blocking kernel call stalls the group.
Monotonic waits have millisecond resolution. The scheduler sleeps the task
when only timers can wake it. A worker can use 32 pthread keys, 32 emulated
TLS variables and 32 C++ thread-local destructors. Emulated TLS uses
posix_memalign and honors over-aligned data. The guest exercises 64-byte
thread-local alignment, 128-byte arrays and page-aligned reallocations.
Detached stacks are reclaimed after switching to another stack.
Use the headers and flags from `user/browser/ports.mk`, `probe.mk`,
`engine.mk` and `foundation.mk`.

The C++ adapter implements the GNU thread hooks needed for the
probe, including join, mutexes, condition variables and steady-clock waits.
The probe instantiates string, vector and atomic templates. It also tests
aligned new and delete, nothrow allocation, Clang's `-femulated-tls`,
global constructors, local static guards,
detached workers and thread-local destruction. The runtime keeps up to
128 exit handlers. Exceptions, RTTI, native ELF TLS and a complete standard library
remain unsupported. Throwing allocation or thread-creation failure aborts
the application. The C interfaces can report resource errors to the caller.

The host VM test injects low-memory failures and checks rollback, isolation
and ownership cleanup. The runtime target builds a separate read-only ISO,
starts a ring-3 probe in QEMU, and reads its result from guest memory.
The probe tests page permissions and reuse, joins, mutex contention,
thread-local values, timers, gzip bounds and corruption, PNG, JPEG and WebP pixels,
SQLite rollback, IPv4 parsing, nonblocking UDP, TCP listening, cancelled
socket waits, session replacement, cookie handling, software GL scissoring,
Cairo transparency and scaling, GLib event delivery, normalization,
combining marks and clipped antialiased pixels. The probe never ships
in the USB image. The restricted QEMU network forwards loopback UDP
port 45462 and TCP port 45463 into the guest. The test checks the TCP
reply on the host and the vectored UDP reply at the guest NIC in
`.storage-test/browser/runtime.pcap`.

The browser SDK accepts IPv4 TCP and UDP sockets with `SOCK_NONBLOCK`.
It converts endpoint byte order and maps native errors to worker-local
`errno`. The adapter supports client connections, binding, endpoint
queries, listening with up to four pending connections, accept, vectored
I/O, shutdown and close. GSocket implements blocking waits over nonblocking
descriptors. IPv6, Unix sockets, multicast membership, ancillary data
and enabling keepalive or address reuse are unsupported. Its `read` and
`write` use socket handles, with console output on 1 and 2. There is no
shared file descriptor table. Polling accepts up to 32 entries and
checks for readiness in cooperative waits of up to 5 ms. GLib reserves
tokens 3 through 15 for context wakeups. Native sockets start at 16.

| Library | Native scope |
| --- | --- |
| [zlib](../third_party/zlib/WYZAR.md) | In-memory deflate and inflate. The browser enables gzip for page requests. File downloads still request identity encoding. |
| [libpng](../third_party/libpng/WYZAR.md) | Fixed-point, memory-only decoder. The browser protects completed image buffers read-only and releases them on navigation or tab close. |
| [stb_image](../third_party/stb/README.md) | JPEG-only memory decoder. The browser checks dimensions before decoding and converts RGB into the same BGRA layout as PNG. |
| [libwebp](../third_party/libwebp/WYZAR.md) | Static lossless and lossy WebP decoding into bounded BGRA pages. |
| [libsoup](../third_party/libsoup/WYZAR.md) | Asynchronous SoupSession and SoupMessage for HTTPS GET, HTTP/1.x request headers and response validation. |
| [SQLite](../third_party/sqlite/WYZAR.md) | Single-threaded, memory-only VFS exercised in the probe. Disk paths, dynamic extensions and WAL are disabled. Browser history is still tab-local. |
| [GLib](../third_party/glib/WYZAR.md) | Selected core APIs for strings, Unicode, collections, threads, queues, timers and main contexts. The session advances requests on the default main context. |
| [GObject and GIO](../third_party/glib/WYZAR.md) | GSocket, TCP connections, pollable streams, listeners, datagrams, object lifetime, signals, list models and cancellation. The reader writes HTTPS bodies through a fixed-capacity GMemoryOutputStream. |
| [Software graphics and keyboard input](BROWSER_GRAPHICS.md) | Cairo image surfaces, Pixman blits, a small libepoxy dispatch table over PortableGL and libxkbcommon keysym conversion. |
| [libwpe](../third_party/libwpe/WYZAR.md) | Software view backend for window events and frame notifications. |
| [libffi](../third_party/libffi/WYZAR.md) | Static x86-64 call marshalling for GObject. No executable allocation. |
| [ICU4C](../third_party/icu/WYZAR.md) | UTF-8 and UTF-16 conversion, case properties and bidirectional text runs from embedded Unicode tables. |
| [HarfBuzz](../third_party/harfbuzz/WYZAR.md) | OpenType shaping in the UI and renderer using the embedded Selawik font. |
| [FreeType](../third_party/freetype/WYZAR.md) | TrueType memory face with a 384-entry grayscale glyph cache. The browser never loads page-supplied fonts. |

GLib uses a UTF-8 locale and the Wyzar console and clock adapters.
The build selects individual functions through link-time section removal.
Some APIs declared by upstream headers have no implementation in this build.
The probe checks GObject signal delivery, list-store ownership, asynchronous
memory reads, GCancellable polling and the page stream's bounds. The GTask
pool manager uses the default main context. Unix signal sources, GIO file
backends, D-Bus, module loading and general subprocess support are outside
this port.

### HTTPS transport

The browser reuses one SoupSession for direct HTTPS GETs. The Wyzar
adapter queues up to eight messages and advances one at a time. The UI
cancels the previous navigation and checks message identity before applying
a completion. GTask and stream splicing deliver the response as GBytes.
The default GResolver routes IPv4 name lookups to Wyzar DNS. The browser
uses the cancellable asynchronous path. A synchronous caller can drive a
private main context. One native lookup can run at a time. IPv6, reverse
DNS and arbitrary record queries are unavailable.

GSocketConnection owns the descriptor. The static GTlsBackend creates
GTlsClientConnection streams over the pollable TCP streams. The client
uses mbedTLS with the bundled CA roots, hostname checks and confirmed UTC.
The reader advances the nonblocking handshake from its event loop.
The backend also implements GTask handshake completion. Client certificates,
custom trust databases and TLS servers are outside the port.
Download polls the descriptor and handles redirects. libsoup builds the
request headers. Before a body
or redirect is accepted, the existing strict parser and libsoup must agree
on status, framing and any declared length. The separate download tool
continues to use its native transport. There is no proxy or HTTP/2 support.

The adapter keeps a single idle TLS connection for up to 15 seconds.
A complete HTTP/1.1 200 response with explicit length or chunked framing
can return the connection to the pool. A change of host or port, an
upgrade, a close directive, pending data, a clock change or a socket event
prevents reuse. The browser can retry a stale connection before any request
bytes have been sent. There is no pipelining.

The browser shares a 32-entry in-memory cookie jar across tabs. Cookies
match the exact HTTPS host and port and the request path. The reader
handles Max-Age, Expires in IMF-fixdate format and deletion. It rejects
Domain, Partitioned and SameSite=Strict cookies. The outgoing cookie value
is limited to 767 bytes. Closing the browser clears the jar. This subset
only supports top-level GETs. The script context has no access to cookies,
sockets, storage or subresource loading.

## Process messaging

The [native IPC interface](../APIDocs/Syscalls.md) launches a child with
two independent queues. Each direction can hold two messages of up to
2048 bytes each. The kernel validates the sender's relationship to the
peer and the caller's pages. A short receive leaves the message queued.
Each HTML navigation starts a fresh `/share/system/webcontent.wiz`. The
child enters the one-way IPC restriction before reading input. If the
kernel rejects this operation the child exits. It accepts HTML and a
pair of flags for scripting and continued interaction. It returns a title,
bounded text runs, links, styling and the next timer delay. Local scripts and explicitly enabled HTTPS
scripts can retain their child for clicks and timers. The permission ends
on navigation. Static pages release their process after layout.
The UI checks counts, offsets, string termination, UTF-8 and style ranges
before committing a response. Each request times out after six seconds.
The UI closes the channel on cancellation, navigation or tab closure. A closed channel discards late output. The UI polls
for exit separately. For the JSC profile the scheduler also
interrupts the child when its parent leaves or closes the channel. Each
successful child receive starts or refreshes a three-second deadline.
The first successful reply clears it so idle tabs can wait between turns.
If a local scripted load loses its child, the UI retries once with scripting
off. A failed HTTPS opt-in leaves the original static document available.

A live tab keeps its child and DOM. The UI dispatches clicks and due timers
to the selected tab, with one outstanding event request across tabs and one
pending click per tab. A reply belongs to its original tab even if focus
changes. Hidden tabs defer timer delivery until selected again. The child
sleeps 16 ms between empty input polls. It sends a new validated snapshot
for each event, and the UI recomputes line breaks and link hit targets.
WebKit IPC encodes the 32-byte Load and 176-byte DidLayout headers with
version, destination and message checks. Clicks and timers use 24-byte frames.
The private protocol transfers HTML, runs, text and links separately as
bounded payloads. Neither side accepts attachments. Update the browser
and webcontent packages together.

The browser lazily launches /share/system/webpaint.wiz for visible page
text. The UI sends a viewport and up to 64 KiB of positioned text runs
through these queues. The child shapes and paints into a BGRA surface.
The UI caches one read-only result by revision and dimensions, rejects
stale results after scrolling or navigation, and composites links and
chrome. Line breaking, networking and image decoding remain in the UI.
A failed helper, a three-second timeout, or a viewport above 1,048,576
pixels triggers local painting. The child is a separate address space.
It has no dedicated security sandbox.

The software libwpe view backend dispatches size changes, pointer events,
keyboard presses and scrolling to the reader. Successful native window
submission triggers the frame notification. The guest tests exercise
those events and verify rendered pixels from two multi-packet requests
to the production helper. No GPU or EGL renderer is needed for this path.

For larger frames the child calls `browser_publish` with a page-aligned,
dedicated BGRA allocation. The parent calls `browser_acquire` before
collecting the child, then uses `munmap` when finished. One frame may
be pending per channel. Physical pages move between processes without a
pixel copy. Exclusive ownership keeps the producer from writing after
publication. The guest probe checks a 128 by 97 frame, including page
padding, read-only delivery and retention across child collection.

Use `browser_spawn` and `browser_ipc` from `user/browser/ipc.h`. The
optional `browser_channel_source` in `user/browser/channel.h` polls one
message every 5 ms when attached to an iterating GLib context. The
callback may retain the immutable GBytes with a reference. Close and
exit deliver EOF after pending messages. Collect a child only after
draining its replies. The source removes itself on EOF or error.

`make test-browser-ipc` runs the host queue tests with sanitizers.
`make test-browser-runtime` also boots a test ISO and launches separate
ELFs. One child inverts a 32 by 16 pixel frame. The parent forwards
the result to another child through a GLib source, compares the returned
pixels and waits for both exit codes. Tests cover both explicit channel
closure and process exit. The test programs stay out of the browser image.

## Architecture and WPE feasibility

The app reuses the existing IPv4, DNS, socket, mbedTLS and HTTP framing code.
The page sink keeps data private until a complete verified response arrives.
WebCore's HTMLTokenizer consumes UTF-8 via WTF strings and a SegmentedString.
AtomHTMLToken resolves tag names, interns qualified attribute names and
keeps the first duplicate attribute. The adapter selects raw text modes
for script, style, title and related tags. It rejects tags above 256 attributes
and limits decoded href and alt values to 2048 and 4096 UTF-16 code units.
Only offsets into bounded text and link storage survive parsing. Tokenization
does not fetch external resources or execute scripts. Clicked links use
WTF::URL with the native HTTPS checks. Both parsers must agree on the host
and port. The native transport continues to handle redirects.
For non-ASCII fragments, ICU resolves the order and direction of visual
runs. The browser maps UTF-16 indices back to UTF-8 bytes before shaping
each run with HarfBuzz. ASCII uses a single left-to-right run.
The application uses shaped advances for wrapping and hit testing. Each
fragment holds up to 255 bytes. Wrapping respects UTF-8 sequences and the
clusters reported within each shaping window. Full paragraph bidi,
script itemization and fallback fonts are still pending. If font startup
fails the page falls back to the system atlas. A private 8 MiB heap supplies
the parser, font and decoder workspaces. Decoded pixels use separate mappings.

The long-term target is [WPE WebKit](https://wpewebkit.org/about/architecture.html).
Browser 0.12 builds WPE WebKit 2.54.5 source units in the reader library
and two more for WebKit IPC. The reader uses WebCore HTML and CSS
tokenization, attribute and name caches, SpaceSplitString class matching,
BoxGeometry, LayoutRect, in-flow and inline formatting constraints, and WTF URL parsing.
Wyzar still supplies the document tree, cascade, wrapping, bindings and
content process. The separate WebCore test below builds upstream DOM and
style sources, WebPage and generated IPC receivers. The packaged browser
still uses the reader.

### Upstream WebCore and WebKit guest tests

Build the source JSC archives first using the instructions below. Keep the
same SDK, JSC build directory and Ruby settings. Install gperf on the build
host. Put these unmodified source archives in `.storage-test/browser/src`
or set `WEBCORE_ARCHIVES` to their directory. The build checks the pinned
SHA-256 digests before extracting the inputs.

* [wpewebkit-2.54.5.tar.xz](https://wpewebkit.org/releases/wpewebkit-2.54.5.tar.xz)
* [cairo-1.18.4.tar.xz](https://cairographics.org/releases/cairo-1.18.4.tar.xz)
* [glib-2.86.5.tar.xz](https://download.gnome.org/sources/glib/2.86/glib-2.86.5.tar.xz)
* [libsoup-3.6.6.tar.xz](https://download.gnome.org/sources/libsoup/3.6/libsoup-3.6.6.tar.xz)

Use a dedicated Linux build directory outside the repository. Start with
a fresh directory when changing the compiler, engine release or platform
configuration. Four concurrent compiler jobs can use several GiB of RAM.

```sh
export WEBCORE_BUILD=/tmp/wyzar-webcore
make -j4 test-browser-webcore WK_JOBS=4
make -j4 test-browser-webcore-preview WK_JOBS=4
make test-browser-webcore-heap
make -j4 test-browser-webcore-document WK_JOBS=4
make -j4 webkit-webcore-link-report WK_JOBS=4
```

The build takes the JSCOnly C-loop configuration and enables WebCore and
WebKit in a separate release tree. It runs the upstream IDL, CSS, IPC and
WPE enum generators. `make webkit-webcore-objects` builds PAL with its
own CMake flags and compiles the translation units listed in
`tools/build_webcore.py` and `user/browser/webcore/DocumentSources.txt`.
The latter group and the offline preview share a precompiled DOM prefix. The upstream sources
include HTMLDocument, the tree builder, DOM bindings, event loop, style
resolution, block and inline layout, WebProcess, WebPage, WebPageProxy,
generated receivers and headless WPE view code. The overlay selects
generic accessibility wrappers and uses the generic WTF event loop with
GLib object headers. The soup cookie and HSTS headers supply declarations
only. The Unix attachment type is used to compile the codecs. Wyzar has
no WebKit Unix socket or file descriptor transfer implementation.

`test-browser-webcore` boots a disposable, offline ISO. Both guest ELFs
must be static and fit the loader limit. The JSC worker drives WTF dispatch
and a timer. A restricted child receives a generated DidScaleView message
over a Wyzar datagram and responds with ViewScaleFactorDidChange. The
adapter only accepts asynchronous scalar arguments. The fixture checks
message type, destination and truncation, HTML entities, CSS pixel units,
a manually configured WebCore box, WPE key conversion and the exact pixels
copied by WebCore's Cairo backend at two scales. The child exits after
one request. No test entry point is installed in the normal image.

Both processes also read the complete offline `tests/pages/tideline.html`
fixture. The build embeds the original bytes. PAL decodes the UTF-8 title
across a split character, then WebCore tokenizes through EOF. The test
checks the stylesheet, three species sections, the final heading, both
SVGs and the closing HTML tag. It parses the SVG paths and draws the
masthead waves on a separate Cairo surface. These checks run without
creating a Document.

The extended target `webkit-webcore-engine` also builds the remaining
supported upstream unity groups and separately generated bindings. It
splits groups into batches of at most ten sources to cap compiler memory.
The five additional font units adapt the upstream Cairo, FreeType and
HarfBuzz paths for a single bundled face. They get font bytes directly
from the executable. The guest has no system Fontconfig database. Its
private libxml build supports push parsing with file output disabled.
The full document guest uses the following platform services.

* The editor copies selected text to a process-local pasteboard. The
  pasteboard has no desktop connection, rich text reader or font transfer.
* The guest adapts WTF path operations and queries its own libc for file
  metadata. Directory enumeration, creation and deletion are unavailable.
* SerializedScriptValue supports ordinary values, including cycles. The
  WebCrypto registry exposes SHA digests through mbedTLS. Key operations
  are unavailable and the serializer rejects CryptoKey objects.
* WebCore builds a local accessibility tree. A bounded notification queue
  records event types without text. A desktop screen reader bridge is
  still needed.
* The offline loader refuses external requests. It has no cookie store,
  downloadable fonts or plugin support. Raster image handling in this
  profile is limited to PNG. WebCore paints inline SVGs directly.

The linker discards unused sections. A passing guest therefore proves
only the paths the test calls. `webkit-webcore-link-report` independently
retains the HTMLDocument constructor, Document::updateLayout,
WebProcess::initializeWebProcess, WebPage::loadRequest and the full
Tideline render function. It writes
one `.missing` file per entry point in
`WEBCORE_BUILD`. A nonempty file identifies unresolved symbols for that
link and fails the target. Adding objects can expose
more dependencies, so the counts are unsuitable as completion percentages.

#### Complete page tests

* `make test-browser-webcore-preview` boots a disposable WyzarOS guest.
  It runs the original Tideline HTML through PAL's UTF-8 codec, WebCore's
  HTML and CSS tokenizers, box geometry, SVG path parser and font platform
  data. A fixture-specific tree and layout routine handles the page's
  desktop CSS subset. HarfBuzz shapes text and Cairo paints into an
  offscreen surface using FreeType and Selawik. QEMU reads the finished
  pixels through the task's page tables. The test checks the title, the
  illustration, three columns and footer before writing
  `.storage-test/browser/tideline-guest.png` at 1200 × 800.
  This test accepts only the embedded fixture. It does not use the
  upstream Document layout pipeline or launch the desktop browser.

* `make test-browser-webcore-reference` loads the same file in a Linux
  WebKitGTK 4.1 WebProcess. It needs GTK 3, Cairo with PNG support,
  DejaVu fonts and a display (or Xvfb). It checks the DOM, grid reflow,
  article and footer positions, horizontal overflow and painted colors.
  Full-page PNGs for 1200 and 390 CSS pixels wide go in
  `.storage-test/browser/webcore-frames/`. This is a host reference.
* `make test-browser-webcore-document` runs upstream WebCore in WyzarOS.
  The test uses embedded Tideline HTML, with page
  scripts disabled. DocumentWriter creates the HTMLDocument. The test
  verifies selectors, text, grid positions, the footer and horizontal
  overflow, then paints through LocalFrameView to a Cairo surface. It
  copies a programmatic selection through the editor, checks an accessibility
  load notification and exercises a cyclic clone, SHA-256 and PNG decoding.
  The browser draws its normal tab strip and address bar above the fixed
  page. The harness compares 100 sampled scanlines against the desktop,
  allowing ten for the mouse pointer and transient overlays. It saves
  `tideline-document.png` and `tideline-window.png` in
  `.storage-test/browser/`.

The stripped test executable exceeds the normal 32 MiB app limit. The
disposable ISO omits the ramdisk shell and supplies the trusted test as
Limine's initial ELF module. The kernel and installed Browser stay unchanged.
The document allocator uses size-based free lists and grows in 256 KiB
increments. The interactive test kernel permits a 256 MiB heap per WebCore
worker. The offline guest still has the ordinary 192 MiB kernel arena.
Each tab owns its worker. The browser closes the old worker's channel
before starting a replacement and keeps its last pixels until the next
paint. The kernel reclaims the arena when the worker is reaped.
`test-browser-webcore-heap` checks alignment, reuse, coalescing and
allocation failures under AddressSanitizer and UndefinedBehaviorSanitizer.

The initial-task test displays a single offline frame. Keep it limited to
trusted inputs.

### Interactive WebCore test browser

With the document test SDK and build directories, run
`make test-browser-webcore-navigation`. QEMU opens Browser on the Wyzar
desktop and loads a temporary HTTPS site. The test checks the following
behaviors.

* A linked stylesheet colors the document. Dragging the window across
  a media query breakpoint changes that color.
* The page displays separate PNG, JPEG and lossless WebP images.
* End and Home reach a footer over 2,000 pixels down and return to the top.
* A relative link opens a second page. An external classic script changes
  its background through the DOM. Back and Forward repeat the navigation.
* The session cookie stays out of asset requests. A redirect target and a
  script on a page with a Content Security Policy header receive no requests.
* A second TLS listener serves a stylesheet, image and classic script
  without credentials. A repeating timer changes the visible background
  twice while the mouse and keyboard remain idle. The second update uses
  requestAnimationFrame.
* An anonymous fetch reads JSON with wildcard CORS permission. The same
  content without permission must reject the promise. Clicking a button
  then fetches plain text from the second listener and changes the page
  color. The local test requires native surface transfer for frames up
  to 1,048,576 pixels.
* A test-only child faults while loading a second tab. The test checks
  the exception log, the browser error, the surviving tab and a subsequent
  navigation. Public ISO builds omit the fault fixture.

The temporary trust anchor and second listener exception live only in
the local test package. The opt-in
`make test-browser-webcore-public` uses the regular CA bundle to visit
example.org. It checks Arabic and Chinese text regions, scrolls to the
end and checks for the
blue link inserted by the site's script. This depends on the live page's
content and styling. Both tests
store screenshots under `.storage-test/browser/webcore-*.png`.

After building the public test package, run
`python3 tests/qemu_browser_sites.py "$WEBCORE_BUILD"` to capture a live
Google query, Wikipedia article and GitHub homepage in fresh guests.
Optional site names are `google`, `wikipedia` and `github`. Review these
screenshots manually. A redirect page is not a successful search.

The disposable ISOs use 1536 MiB of guest RAM. Only their test kernel
permits an 80 MiB ELF at `/share/system/webcore-page.elf`. The regular
kernel retains its 32 MiB limit. The USB image and installed browser
keep their existing reader.

The WebCore worker embeds DejaVu Sans and Droid Sans Fallback alongside
Selawik. WebCore selects a fallback per character cluster. FreeType and
HarfBuzz use the same font for shaping and drawing. See
`assets/fonts/webcore/` for licenses and attribution.

#### Process and network boundaries

Each HTML navigation starts a restricted page process. The worker calls
WebKit::InitializeWebKit2() before constructing its WebCore page. WebCore's
DocumentWriter builds the document. The guest loader queues WebCore
SubresourceLoader objects and delivers responses through their normal
completion callbacks. JavaScriptCore runs scripts inside that worker.
The main frame keeps its sandboxed opaque origin. WebCore receives the
document's Content Security Policy with the main response. For documents
with a policy, the parent also restricts asset requests to explicit self
and exact HTTPS hosts. Styles and images follow style-src-elem, style-src,
img-src and default-src in fallback order. Anonymous script requests need
an explicit script-src-elem or script-src match, JavaScript MIME type and
a wildcard CORS response. Classic no-CORS scripts, data requests, forms
and storage remain disabled on this path. Combined, repeated, oversized
and non-ASCII policies disable scripting and external assets. Local GLib
resources are denied.

Browser owns HTTPS, history and the cookie jar. It compares each asset
with the final document origin. Cross-origin embeds require HTTPS port
443 and a public IPv4 destination checked after resolution. WebCore
accepts no-CORS image, stylesheet and classic script loads. For CORS
requests the opaque page origin is sent as `null`. Data requests use
GET and require application/json or text/plain with a single wildcard
Access-Control-Allow-Origin header. The browser supplies its own headers.
Preflight, credentialed requests and arbitrary methods are unsupported. Asset
requests omit cookies, ignore Set-Cookie, reject redirects and require a
matching media type. Each document can request up to 160 assets.
Queued stylesheets take precedence over module preloads. Once the heap
has committed 192 MiB of the 256 MiB allowance the worker declines
additional script resources to leave space for rendering.
Two adjacent image requests can share a turn using independent TLS
connections. The broker advances both cooperatively and delivers the
results in document order. Other requests remain serial.
Completed asset requests can extend the initial 45-second timeout up to
120 seconds overall. After an interactive page with a policy loses its worker during repaint,
the UI can retry the most recently buffered document once with scripts
disabled. It reuses the HTML, discards pending input and keeps the history
position. External assets may be fetched again. Starting a navigation
invalidates the recovery buffer.
The software view requests images eagerly, paints
synchronously and passes SVG image responses to WebCore.
The WebCore browser accepts up to 4 MiB of HTML after decompression.
Scripts can use up to 4 MiB. Other assets are capped at 512 KiB.
The worker yields between batches of
four resources for progressive painting. The parent offers each resource
in tagged transfers of at most 512 KiB. The renderer acknowledges each
nonfinal chunk by tag before the parent offers another. The child takes each mapping once,
copies it into its decoder buffer and releases it. If an offer fails, the
public build falls back to datagrams. The local fixture requires successful
page transfers. Its 520 KiB module exports a value after the first chunk.
The default fixture uses gzip. To exercise a large response on the wire,
run `python3 tests/qemu_browser_webcore.py "$WEBCORE_BUILD" --modules --raw-module`
after building the worker, with `WEBCORE_BUILD` set to its build directory.

Anonymous CORS stylesheets require a wildcard response
and a CSS media type. The worker converts bounded
JPEG and static WebP images to PNG for WebCore's guest image decoder.

Page Up and Page Down scroll by a viewport with a 40-pixel overlap.
The worker stays alive after painting. The visible tab periodically
requests an event loop turn. RunLoop cycles service timers and newly
queued loads. The document also services animation frame callbacks. Unchanged frames skip compression and transmission.
Background tabs pause until selected again. Resize and scroll requests carry
the current viewport and vertical offset. WebCore lays out the existing
DOM and paints only the viewport. Non-link clicks are sent as viewport
coordinates for elementFromPoint and HTMLElement.click(). This provides
DOM activation without a full pointer event sequence.

The worker copies changed frames of up to 1,048,576 pixels to a private
mapping and transfers the pages to its parent through Wyzar IPC. The UI
checks the sender, dimensions and byte count and displays the read-only
mapping until replacement or close. Larger frames and failed publications
use compressed IPC. The UI validates up to 64 visible link rectangles. Paints are bounded to
1440 by 1024 pixels. Tall pages scroll beyond that buffer. Larger windows
can leave unused space. Link rectangles are approximate for overlapping
elements. Closing a tab releases its worker and pixel buffer.

#### Input and private profiles

Click a text input, search field or textarea to type printable ASCII.
Backspace, left and right arrows, Ctrl+A and short ASCII pastes work
through the foreground worker. The queue holds 64 bytes. Enter in a
single-line field and submit buttons can navigate to a same-origin
HTTPS GET or URL-encoded POST. WebCore runs form validation, the submit event and form data
serialization. The parent independently checks the gesture and origin.
Forms are disabled on restricted pages and on documents containing
password or file inputs or HTTP-equivalent metadata. The encoded POST body
is limited to 495 bytes. The broker rejects POST redirects. File upload,
password entry and input methods remain unsupported.

The foreground worker runs scroll and resize steps and delivers layout
and intersection observations. Active top-level pages can use localStorage
and sessionStorage. The broker keys each snapshot by the HTTPS host and
port from its navigation URL. Each store has room for 12 origins with six
entries per origin. Keys and values hold up to 32 and 92 UTF-16 code units
respectively. A new document gets the latest available snapshot. Open
documents do not receive storage events or live merges. Simultaneous
writers can overwrite each other and additional origins cannot persist.
Session storage belongs to a tab and is cleared on close.

Profiles are optional. In a fresh WebCore browser window, Ctrl+Shift+P
opens a masked prompt for a separate random 128-bit key entered as 32
hex digits. Keep the key outside Wyzar. Losing it loses the profile.
Ctrl+Shift+K toggles restricted loading for the current origin and reloads
the page. This blocks scripts, data requests, forms and external assets
without a matching policy. The profile stores up to 16 origin restrictions
along with local storage and the unexpired persistent subset of the
32-cookie jar. Session cookies
stay in memory. Ctrl+Shift+P saves an unlocked profile. A clean exit also
attempts to save. The file is `/home/.browser-profile`, authenticated and
encrypted using PSA AES-GCM with a fresh nonce per write. Remove it after
closing the browser to forget the profile. Only a persistent writable
home directory retains the file across reboots. The disposable test uses
a separate temporary file and checks wrong-key and tamper rejection.
There is no OS keyring integration, rollback protection, automatic unlock,
multi-writer coordination or IndexedDB support.

#### WebProcess integration

Each navigation in the test browser starts a restricted Wyzar process.
Its main thread runs the upstream WebProcess singleton. The local
controller sends the generated InitializeWebProcess, MainThreadPing and
CreateWebPage messages over GLib IPC. LoadRequest starts a native
main-frame navigation. The controller checks the navigation URL and the
response URL, status and MIME type. The restricted loader consumes the
parent's buffered HTML once and delivers it through SubresourceLoader.
The worker does not issue a second network request. Service workers are disabled. The worker creates one private WebPage
with a fresh frame identifier and an opaque origin. It uses WebPage's main
frame, loader and software drawing area. A foreground tick drives the
run loop and Cairo paint. The browser receives frame metadata and an
immutable snapshot over the existing kernel channel.

Run `make test-browser-webprocess` for the offline guest test. It checks
the IPC handshake, 128 KiB HTML transfer, title change after ten nested DOM events, background
pixel, page progress and agreement between explicit and implicit atom
lookups in JavaScriptCore. The guest also serializes and restores a service worker
registration key and checks its scope, port and top-level origin.
Run the navigation test above to exercise the parent and child together.

The controller and network endpoints are local to the worker. Their
bounded packet queues support duplicate read-only snapshot handles.
They do not implement a system-wide Unix socket API. WebKit's service
notifications terminate locally. The local page proxy receives WebKit start,
change and finish progress messages. The browser paints the estimate from
each frame below the toolbar. The renderer runs on a 4 MiB stack and uses
the WebProcess JavaScript VM. The Wyzar browser still owns HTTPS,
cookies, navigation, history and input. It supplies top-level HTML over the Wyzar
channel and serves the restricted loader. Worker cookie writes,
key import and injected bundles are disabled. A standalone WebKit
UIProcess and NetworkProcess still require integration.

Run `make webkit-service-link-report` separately to retain WebProcessPool,
NetworkProcess, NetworkConnectionToWebProcess, SWServer and
WebSWServerConnection constructors. It also checks page creation,
network initialization, job scheduling and registration lookup. Each
entry point has its own list of missing symbols. Network and service worker
checks link the Soup storage session and cookie jar separately from the
renderer, which has no cookie access. The command fails while dependencies
remain unresolved. Constructor
linkage alone does not exercise process launch, registration, worker
execution or fetch interception.

The foreground tick is throttled and does not provide display-rate
animation. General asynchronous applications, arbitrary DOM input,
general form submission and full browser security policy enforcement remain outside this
test. Use controlled pages without credentials.

### Source-built JavaScriptCore

The interpreter build uses the [WPE release](../third_party/webkit/WYZAR.md)
and the [ICU 77.1 archive](../third_party/icu/WYZAR.md). Use the Clang SDK
above, CMake, a C++ build environment, ICU development files for CMake
discovery, Ruby 3, Perl, Python, ar and ld.lld. The guest build also uses
icupkg, GCC with libstdc++ development headers (tested with GCC 11 on
x86-64 Linux), binutils and the normal QEMU test tools. Use CMake's Unix
Makefiles generator so the guest build can reuse WTF's compile flags.
Put the build and extracted release on a Linux filesystem. Choose a fresh build directory when changing
release, compiler, headers or configuration. These commands run in order.

```sh
export WK_SOURCE=/path/to/wpewebkit-2.54.5/Source
export ICU_ARCHIVE=/path/to/icu4c-77_1-src.tgz
export JSC_BUILD=/tmp/wyzar-jsc
make webkit-jsc-source WK_JOBS=4
make test-browser-jsc-source
make test-browser-jsc-guest
make test-browser-jsc-sandbox
```

The first step builds ICU common and i18n with embedded data, then builds
the JSCOnly C-loop interpreter from a private copy of the release. JIT and
WebAssembly are off. The build uses emulated thread-local storage and
optimizes for size except for the generated C-loop dispatch unit. That
unit uses `-O1` with a 64 KiB stack frame check. Rebuild existing
interpreter archives with `make webkit-jsc-source` to pick up this change.
The Linux test isolates the VM and its WTF symbols in an adapter library. It runs the content suite and a separate
process over a socket pair using the guest's page loop and IPC frames.
The test rejects direct dependencies on shared ICU or JavaScriptCore.
It exercises localized number formatting, Unicode normalization, page
updates, malformed requests, truncated input and child shutdown. Only
use trusted offline fixtures here. Linux supplies POSIX services.

The guest test links two static Wyzar executables. `make webkit-jsc-source-link`
alone builds the packaged `build/browser/jsc/source-content.elf`. The
QEMU test checks both executables for unresolved symbols, dynamic loading
and script engine identity. It boots a temporary ISO with no network adapter
and replaces only the ISO's initial shell executable with the test fixture.
The kernel loads the fixture through the usual ELF file loader.

The fixture creates a VM on a cooperative worker with a 2 MiB stack.
It checks an array reduction, a Promise, synchronous garbage collection,
Intl formatting, Unicode normalization and exception handling. It then runs
the bundled Browser Lab page through the reader's DOM bindings, layout,
click handler, microtasks and timer. The test reads results through the QEMU
monitor and requires VM release and successful worker join.

Guest-specific WTF objects use saved stack pointers and cooperative worker
pinning for collection. Elapsed-time waits use the monotonic clock even
before the system has confirmed UTC. The guest uses compact ICU data for
English and root locales, [C++ runtime sources](../third_party/jsc-abi/WYZAR.md)
and [musl helpers](../third_party/musl/jsc/WYZAR.md). The runtime supplies
random bytes from Wyzar. Dynamic libraries and general file access are
unavailable. Releasing pages via MADV_DONTNEED clears writable private
memory without reclaiming physical frames.

The sandbox test uses a second disposable ISO. A native test parent launches
the packaged webcontent child over ordinary IPC. It checks Intl, forces a
runaway script to hit the kernel deadline, checks a 64 MiB allocation fails,
then opens Browser Lab in a fresh process. The desktop test also enters a
looping data URL, checks the recovered text and opens another scripted page.

### Runtime build and upstream comparison

These optional targets keep the development tools separate from the USB image.

* `make webkit-vm` checks VM.cpp with the target flags and verifies VM symbols.
* `make webkit-jsc-adapter` compiles the JavaScriptCore C API adapter with
  guest flags. It has the same DOM and event interface as the QuickJS adapter.
* `make webkit-runtime WK_SOURCE=/path/to/wpewebkit-2.54.5/Source` uses
  a local [release](../third_party/webkit/WYZAR.md), Ruby 3, Python, Perl,
  tar and ld.lld. Use a Linux filesystem for the source and temporary files.
  Set `RUBY=ruby3.0` or `WK_JOBS=2` to select a Ruby executable or reduce
  peak memory. A temporary include tree combines release headers and port
  changes. The build generates bytecodes, reads settings and offsets from
  target objects, and emits C-loop interpreter code. It combines 29 units,
  including the JS API, heap, interpreter, VM, parser and WebCore EventLoop,
  into `build/browser/jsc/runtime.o`. The adjacent `unresolved.txt` lists
  external symbols before linking other libraries. This relocatable object
  cannot run on its own. Rebuild it when target flags or headers change.
* After this build, `make webkit-jsc-link` attempts to link the restricted
  content process against JavaScriptCore in place of QuickJS. This
  development target still lacks the platform run loop, VM thread context,
  interpreter slow paths, ICU services and many JS runtime objects. Adding
  VM entry points makes more call paths reachable during section garbage
  collection, so symbol counts alone cannot measure completion. Inspect
  `build/browser/jsc/link.log` for the full linker diagnostics. The target
  leaves the working executable and browser image untouched.
* `make test-browser-jsc` runs the document suite on Linux via the
  JavaScriptCoreGTK 4.1 shared library with JIT disabled. Use
  `WEBKIT_HOST_LIBS` for a nonstandard library path. The test requires
  Clang, lld and timeout. A version script isolates the target WTF symbols.
  This harness runs trusted fixtures only. It lacks guest process isolation
  and QuickJS memory accounting.
* `make test-browser-upstream` uses Linux WebKitGTK 4.1, GTK 3 and an
  available display (or xvfb-run) to run Browser Lab in an offscreen web
  view. The upstream WebProcess must lay out the document, hit-test a
  button, run the Promise and timer, and reflow at a narrower width.
  Two Cairo snapshots verify foreground colors before and after the click.
  This compares against the host engine, which may differ in version from
  the pinned WPE sources. No host library is packaged for WyzarOS.

### Content process limits

* The document tree allows 8191 nodes, 48 levels during parsing and
  1 MiB for strings. It handles common implied paragraph and list closures
  and supplies an implicit body for fragments. Common table fragments get
  implied row groups and rows, and adjacent cells close the preceding cell. It lacks the complete HTML5
  insertion modes and malformed-table handling. Documents over the tree
  budget fall back to static token-based reading inside the child.
* WebCore tokenizes embedded stylesheets and inline declarations and
  resolves property names and keywords with its generated lookup tables. The UI
  lays out styled text with wrapping and link hit testing. The cascade
  accepts single tag, class or ID selectors, comma lists and inline
  declarations with !important priority. WebCore token ranges delimit blocks
  and nested component values. The reader accepts one to four pixel values
  for padding and applies the horizontal components. It handles display, text color, pixel font size, width in
  pixels or percentages, min-width, max-width, border-box sizing, horizontal padding,
  line height, alignment, whitespace and limited spacing. The limits are
  192 rules, 32 KiB per style block and 4 KiB per inline declaration.
  Flex, grid, positioned boxes and full selector matching remain open.
* The reader accepts up to 16 classic inline scripts of up to 32 KiB
  each. The JSC process has an 8 MiB user allocation arena and a separate
  32 MiB private mapping range including its guarded 2 MiB worker stack.
  The executable and static data are separate. The lightweight
  [QuickJS](../third_party/quickjs/WYZAR.md) profile uses a 2 MiB runtime
  limit, a 48 KiB stack budget and an interrupt hook with a 350 ms deadline.
* Bindings support title, body, getElementById, simple document and element
  querySelector, createElement, textContent, element traversal, className,
  classList, selected style setters and appendChild with cycle and depth
  checks. Clicks bubble and support stopPropagation and one-shot listeners.
  The event loop supports DOMContentLoaded, load, Promise jobs, queueMicrotask,
  timeouts and intervals. Budgets include 1024 binding calls per turn,
  256 follow-up turns, 32 timers and a maximum delay of 60 seconds.
  Automatic subresources, animation frames and scroll events remain open.
* `make test-browser-content` checks the tree, interpreter, script errors
  and loops, layout and rejected IPC output. The QEMU tests check colors
  of script-generated text, opt-in HTTPS execution, CSP suppression,
  reload behavior and connection reuse.

`make test-browser` runs the host reader tests against the legacy libxml2
adapter and the production WebCore adapter. The latter also checks HTML5
entities, raw text, malformed input, attribute limits and URL interpretation.
The guest probe additionally tests atom interning, WebCore rectangle
intersection, WebKit cache policy, CSS keyword lookup, JavaScriptCore lexer
character handling and Yarr syntax checks.
Yarr checks regular expression patterns without running JavaScript.

The following audit covers the direct requirements visible in
[OptionsWPE.cmake](https://github.com/WebKit/WebKit/blob/main/Source/cmake/OptionsWPE.cmake)
and the [native ABI](../APIDocs/Syscalls.md). It is a starting inventory.
The full dependency graph still depends on the eventual WPE port options. Run `python3 tools/browser_audit.py` to probe the native SDK.
A header check does not establish runtime compatibility.

| Area | Gap and next test |
| --- | --- |
| Target runtime | Replace host declarations with a target sysroot and extend C++ ABI coverage as additional units are linked. |
| Threads and mappings | Design preemption, address-space lifetime and TLB invalidation across CPUs before running workers in parallel. Keep JIT disabled. |
| Process boundaries | Add kernel readiness notifications, handle passing, frame recycling and renderer crash recovery. |
| Text and data | Add ICU break iteration and collation, fallback fonts and full libxml2. Add SQLite file locking and persistence separately. |
| Networking | Add per-connection TLS state for concurrent subresources and enforce a site policy for cookies. |
| Rendering | Connect the software backend to a WebKit view, implement buffer exchange and extend GL dispatch and keyboard layout support as needed. |
| Optional features | Evaluate crypto, accessibility, Wayland, DRM and GStreamer according to the selected options. Delay multimedia until a minimal web process can display local HTML. |

A full WPE build, Gmail and streaming remain outside this version. The target header probes show why compiling a host WPE binary
would not test the native OS port.
