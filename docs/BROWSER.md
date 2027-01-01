# Browser in the main OS

## Build and run

For a fresh Ubuntu 22.04 x86-64 checkout, run `./setup.sh` once (or `make setup`).
It installs missing host packages with sudo, downloads hash-verified source
archives and SDK packages, initializes the pinned Limine submodule and builds
JSC before WebCore. The generated `config.local.mk` remembers stable Linux cache
paths under `~/.cache/wyzar/` and enables optimized builds and QEMU networking.
Then use `make clean && make iso && make run`. Setup can be interrupted and
rerun; existing configurations, verified downloads and object caches survive.
Use `./setup.sh --jobs 2` on machines with less build memory. `make setup-check`
checks readiness without installing packages or changing the build.

The remaining instructions describe manual setup and individual build stages.

Use the normal x86-64 WSL/Linux environment with Clang and C development
headers. The browser is part of the normal OS build. Install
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

Browser 0.13 uses WebKit with JavaScriptCore. Build [JavaScriptCore](#source-built-javascriptcore)
and prepare [the WebCore source archives](#upstream-webcore-and-webkit-guest-tests).
Save WK_SDK, JSC_BUILD, WEBCORE_BUILD, Ruby and any private generator tool
paths in the ignored `config.local.mk`; see `config.local.mk.example`. Make
exports these settings to its build scripts. Plain `make clean && make iso && make run`
then reuses the prepared upstream caches while rebuilding project outputs.
Standalone test scripts still need the cache path passed explicitly or exported
in their shell. Keep caches outside temporary directories for long-term use.

```sh
make -j4 webcore-page-worker
make -j4 iso OPT=-O2
python3 tests/qemu_browser_test.py --start --public --ethernet
python3 tests/qemu_browser_test.py --open
python3 tests/qemu_browser_session.py
python3 tests/qemu_browser_hints.py
python3 tests/qemu_browser_unicode.py
python3 tests/qemu_browser_frames.py
python3 tests/qemu_browser_boundary.py
python3 tests/qemu_browser_email.py
python3 tests/qemu_browser_silent.py
make test-browser test-browser-ipc test-browser-webcore-heap test-https
make -j4 test-browser-webcore-navigation OPT=-O2
python3 tests/qemu_browser_sites.py "$WEBCORE_BUILD" github --cpu --exercise --settle-seconds 200
```

Bookmarks stay in memory unless you unlock a profile first. The request log
always stays in memory and omits URL paths, queries, bodies and cookies.
Esc closes each panel.

The isolated USB build uses `.storage-test/browser/webkit-013.img`.
Use a 192 MiB or larger ext4 root for a new browser image. The older 128 MiB test image is left untouched.
The standard OS build installs the same Browser package and page worker.
A staged `build/browser/webcore-page.elf` can be reused for unrelated OS
builds. Run `make webcore-page-worker` after changing external libraries or
the SDK. Use 1536 MiB of RAM for interactive QEMU testing. Run guest
tests sequentially because they share capture paths and monitor ports.

## Loading and download scheduling

Wyzar accepts up to eight HTTP/1.1 informational responses before the
final response. It checks the header syntax and framing of each message
and ignores interim metadata, including Early Hints preload links, cookies
and policy headers. Protocol upgrades, interim body framing and missing
final responses fail the request. Run `make test-https` for parser tests.
The disposable HTTPS test in `tests/qemu_browser_hints.py` exercises a
103 followed by a relative redirect, chunked gzip HTML and a script that
turns the page green. Its test certificate is confined to the test package.

For top-level HTTPS navigation Wyzar advertises application/json and
displays that MIME type as escaped text with scripts disabled. The text
and its escaped representation must fit the normal document budget.
The same guest test serves compressed JSON containing HTML-like text and
checks that the embedded image URL is never requested. This viewer does
not parse, validate or pretty-print JSON. Resource requests and XHR keep
their own MIME and origin checks.

After an interactive streaming worker stops during a refresh, the browser
can restore the current tab once from the complete verified HTTP 200 HTML
GET. Recovery uses the existing decoded bytes, keeps the current history
entry, disables scripting and preserves the broker's resource policy.
The replacement worker may request allowed styles or images. If the
original document was active and had no HTTP Content-Security-Policy
header, automatic recovery retains anonymous public HTTPS images on
port 443. Address checks also apply to same-host images and redirects.
Manual script restrictions and documents with a policy header keep
the existing restricted rules. The browser never
resubmits a form or repeats the top-level GET. Incomplete streams and
verification pages are ineligible. The local article fixture in
`tests/qemu_browser_hints.py` stalls a timer after first paint and checks
that Page Down works on the restored document with only one article GET.

The main HTML parser receives decoded bytes during the network download,
including gzip responses. It receives EOF only after HTTP framing and gzip
validation succeed. After the first visible frame it consumes larger HTML
batches. Script and stylesheet queues recycle consumed entries instead of
stopping after 160 lifetime requests; both the outstanding queue and total
request count remain bounded.

Up to four binary GET responses can progress across foreground turns, beside
two ordinary asset lanes and the main document. Each binary lane has a bounded
512 KiB buffer. XHR progress uses a validated Content-Length when present;
chunked responses keep an unknown total. Rendering and input continue while
these transfers wait for bytes. Aborted transfers release their lane.
This enables download measurements on Fast.com; upload tests still require
additional POST support. Live-site completion is recorded separately in the
test image's performance notes.

The UI uses the same 12-second quiet renderer-turn allowance as the kernel,
so a permitted long script is not killed prematurely by a shorter UI timeout.
JavaScript stays enabled. Compilation, script execution and software rendering
can still make large sites slow; this is not a 60 FPS guarantee.

## Browser test artifacts

Run `python3 tools/browser_artifacts.py` to preview disposable artifacts.
Add `--prune` to remove only Git-ignored numbered test images outside the
two newest builds and pinned build 013, their matching launchers, and PPM
captures older than an hour that have a PNG copy. Source files and PNG
diagnostics are retained. `--keep-images N` keeps additional images.

## Using the browser

Launch Browser from Start or run `run /bin/browser.wiz`. The shell command
`open https://example.org/` passes an address to Browser using OPEN_WITH.
Review it and press Enter to connect. Other apps can pass HTTPS links up
to 254 bytes through the same interface. Use a working
Ethernet or Wi-Fi connection, hardware entropy and [confirmed UTC](SECURE_PLATFORM.md).
After switching interfaces reload the page. A bare host uses HTTPS.
Same-origin HTTP redirects with an explicit zero Content-Length can reuse
their verified HTTP/1.1 connection. Redirect bodies that were not consumed
require a new connection. Each redirected address still passes URL checks.
An explicit query such as `?linux` sends the search to Google. For the
first results document the browser can follow one script-requested HTTPS
GET to www.google.com/search on port 443 with the same query. A
temporary cookie is optional. If supplied it must pass validation.
The continuation and HTTP 429 pages cannot take another automatic hop. The
browser rejects duplicate query keys and changes of query or origin.
Google can still request verification or return HTTP 429. Browser displays
HTML rate-limit responses with a warning and does not retry them.
When a response includes a numeric Retry-After header, the warning shows
the requested delay in seconds. Browser flags common reCAPTCHA markup on
HTTP 429 pages and on Google's verification route. In a live USB snapshot
test under QEMU, Google's checkbox stayed visible for 79 seconds after
it appeared. In a later QEMU run, build 018 displayed a checkbox and
then lost the page worker to a frame timeout. Build 020 kept the worker
alive but received HTTP 400 for a child document after two successful
frame loads. The control was blank before input. Ctrl+I records hosts
and status codes, so this trace cannot establish why the server rejected
the request. In a live QEMU check on build 022 all three frame
requests returned HTTP 200. The last frame displayed a reCAPTCHA
unsupported-browser notice. This does not establish why an earlier
request returned HTTP 400. A build 029 live check again showed the
unsupported-browser frame and a top-level solveSimpleChallenge
ReferenceError. The earlier access-control console error did not recur.
A same-origin data response was refused for its content type. The
request list records hosts and categories, so it does not identify that
endpoint. The local fixture deliberately throws a missing-callback
ReferenceError on load and still completes both widget submissions.
Challenge completion and the return to
results remain unverified. See [Google's browser requirements](https://support.google.com/recaptcha/answer/6223828?hl=en). Widgets that require nested frames or credentialed requests
can still fail. The local `--rate-limit` test checks addressed messages,
cookie isolation, visibility after a timeout and the widget's CDN
dependencies under require-corp, including refusal of a no-CORS script
without explicit resource permission. It also checks a Save button in the
frame. A request before input must be blocked. One click must send the
5,008-byte JSON body once without cookies and paint the success colour.
A second click requests a MessageChannel from the parent. The child
must receive the transferred port and exchange messages in both directions
before sending XMLHttpRequest with withCredentials enabled.
Use public pages without credentials.
Password entry, file uploads and service workers are unsupported.
Initial HTML video/audio support covers H.264/AAC MP4, AAC M4A, MP3 and PCM16
WAV with basic controls. Files download before decoding; streaming-media
protocols and Web Audio remain unsupported. See [Browser media](BROWSER_MEDIA.md)
for limits and QEMU verification, and [main integration](BROWSER_MAIN_INTEGRATION.md)
for the proposed move into the main OS image.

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
| Ctrl+D, Ctrl+B | Toggle a bookmark, open bookmarks for this window |
| Ctrl+H | Open the current tab history |
| Ctrl+I | Show the last 32 requests and input events across tabs. The list follows new entries at the top and pauses when scrolled. Frame identifies embedded HTML. Drop gives the reason no body reached WebKit |
| Ctrl+Shift+K | Toggle restricted loading and reload. This disables scripts, form submissions and data requests. |
| Ctrl+Shift+C | Toggle UI and page worker CPU plus load timings for successful HTML navigations |
| Ctrl+Shift+F | Show per-stage page timings and changed frame rate |
| Ctrl+Shift+L | Review a pending same-origin GET in the address bar. Enter opens it and Escape cancels editing. |
| Ctrl+Shift+P | Unlock a profile in a fresh window or save an unlocked profile |
| Ctrl+Shift+S | Replace the saved list with the current tab addresses in the unlocked profile |
| Ctrl+Shift+T | Show saved addresses and choose one to reopen in the current tab |
| Ctrl+R, Esc | Reload or stop loading |
| Wheel, arrow keys, Space, Home and End | Scroll the page |

CPU figures use the same scheduled cycles and elapsed cycles as Task
Manager. The optional display updates once per second. At widths of 800
pixels or more, JS on or JS off reports the worker's script setting.
Individual scripts can still be denied by the page's content policy. At widths of 700
pixels or more, Desktop GPU or Desktop CPU indicates the OS compositor
reported by GPU_INFO. This does not measure GPU use by the page.
A sample alone repaints the counters and publishes the bottom 26 rows.
The compositor can reuse the rest of the previous snapshot once both
buffers are current. Resize and stale revisions force a full copy.
Idle foreground ticks still service timers and check link geometry. When
metadata is unchanged and WebKit has no scheduled drawing, the worker
can skip up to five consecutive Cairo paints. Input and pending resources
bypass this optimization. The next paint verifies the viewport again.
The foreground page waits up to 1.5 seconds between ticks after eight
identical frames. Queued resources, input, scrolling and resizing bypass
this delay. Quiet pages may deliver timers late. Pages sums live
workers across this window's tabs. A new PID needs two samples. A worker
that exits between snapshots may be missed. These are guest process
percentages, separate from host QEMU usage. The public site test with
`--cpu` saves a baseline and ten-second screenshots during settling.

Each window supports five tabs and 16 history entries per tab. HTML and
escaped plain text use WebKit. Standalone images use native decoders.
The old reader and QuickJS remain only in compatibility tests.

## Runtime and mappings

Browser 0.13 requires ABI 44 and IPC_RESTRICT_WEBCORE for the bundled worker. Applications using IPC messages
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
| [GObject and GIO](../third_party/glib/WYZAR.md) | GSocket, TCP connections, pollable streams, listeners, datagrams, object lifetime, signals, list models and cancellation. The browser writes HTTPS bodies through a fixed-capacity GMemoryOutputStream. |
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
The browser advances the nonblocking handshake from its event loop.
The backend also implements GTask handshake completion. Client certificates,
custom trust databases and TLS servers are outside the port.
Download polls the descriptor and handles redirects. libsoup builds the
request headers. Before a body
or redirect is accepted, the existing strict parser and libsoup must agree
on status, framing and any declared length. The separate download tool
continues to use its native transport. There is no proxy or HTTP/2 support.

Each asset lane can retain one verified TLS connection for up to 15
seconds across successive paint batches of the same WebCore worker.
The browser releases both on navigation and checks the worker identity
and public-address policy before reuse. Ctrl+I marks reused requests
with TLS.
A complete HTTP/1.1 200 response with explicit length or chunked framing
can return the connection to the pool. A change of host or port, an
upgrade, a close directive, pending data, a clock change or a socket event
prevents reuse. The browser can retry a stale connection before any request
bytes have been sent. There is no pipelining.

The browser shares a 32-entry in-memory cookie jar across tabs. Cookies
match the exact HTTPS host and port and the request path. The jar
handles Max-Age, Expires in IMF-fixdate or DD-Mon-YYYY format and
deletion. A matching Domain attribute is narrowed to the issuing host.
The jar rejects Domain on __Host- cookies, single-label or mismatched
domains, Partitioned and SameSite=Strict cookies. Each pair is limited
to 767 bytes. Closing the browser clears the jar. Scripts cannot read
the server cookie jar. The first Google Search document can read back
its own temporary assignment of up to 1535 ASCII bytes. The UI checks
the destination and stages one pair only for the exact continuation
request. It never persists the pair or includes it on asset requests.

## Legacy reader messaging and graphics tests

This section describes the compatibility fixtures only.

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
increments. General blocks have 16-byte headers. Free list links use the
released payload. Empty prefixes from aligned allocation stay out of the
lists until coalesced. Reallocation can split an unused suffix or consume
the following free block inside one reservation. The interactive browser permits a 256 MiB heap per WebCore
worker. The offline guest still has the ordinary 192 MiB kernel arena.
Each tab owns its worker. The browser closes the old worker's channel
before starting a replacement and keeps its last pixels until the next
paint. The kernel reclaims the arena when the worker is reaped.
`test-browser-webcore-heap` checks alignment, reuse, coalescing and
allocation failures under AddressSanitizer and UndefinedBehaviorSanitizer.

JavaScriptCore cell storage uses 15 aligned 16 KiB slots inside a charged
256 KiB allocation. Bookkeeping stays outside live collector objects.
The last release returns the whole allocation to the general lists.
Small heap objects up to 128 bytes share a slot by 16-byte size class.
Their free chains live in that slot. A bitmap distinguishes them from
JavaScriptCore cells. Empty slots return to their original batch.
The resource admission threshold remains 192 MiB of committed arena
space. The interpreter stays in the C loop without a JIT. The build
optimizes nine profiled parser, bytecode, runtime and collector units for
speed and treats a compiler stack frame over 64 KiB as a build error.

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
* A second listener also hosts a child frame. The test checks anonymous
  HTML requests, isolation from the parent DOM, nonce enforcement,
  animation callbacks, two-way postMessage, a held mouse press, release,
  click and typing. Two other
  documents refuse embedding. To run just this fixture, use
  `python3 tests/qemu_browser_webcore.py "$WEBCORE_BUILD" --frames`.
* An anonymous fetch reads JSON with wildcard CORS permission. The same
  content without permission must reject the promise. Clicking a button
  then reads text through Fetch and XMLHttpRequest. Both requests must
  omit cookies and send the document origin. The page changes color only
  after the second response.
* An external module imports a 520 KiB dependency. A CSS animation must
  finish and dispatch its completion event before a click schedules a
  dynamic import from a timer while CSP blocks an inline script.
* The local test requires native surface and frame metadata transfers.
  WebCore paints directly into transferable BGRA pages when available.
  The kernel accepts up to 1,474,560 pixels from WebCore workers.
* The gzip fixtures exercise a document spanning two compressed members
  and a damaged response that requires one uncompressed GET retry.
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
With `--cpu`, the test reports the first capture with sufficient document
text as an upper bound on time to visible content. This includes host
screenshot time and does not imply the page has finished loading.
The default sites are `google`, `wikipedia` and `github`.
The reddit and fast cases visit www.reddit.com and fast.com. The fast.com
capture limits its settled sampling interval to 15 seconds and omits
scroll testing because it starts a bandwidth test automatically. Network
throughput in QEMU reflects both the emulated machine and this port.
Local --binary-stream --auto-form checks cover data progress, abort,
CORS rejection, Blob size and slices, object URL reads and form navigation. Use `google-home`
to check the landing page separately, `google-form` to enter a search on
that page, or `github-repo` to load the Linux repository. Review these
screenshots manually. A redirect page is not a successful search.
The test checks for worker exits, error status text and a visible change
after Page Down. Google query tests also require a populated results area.
A worker interrupted after the parent closed its channel is logged separately.
A short page can fail that check. With `--exercise` it also drags the
window edge, sends Page Down and Home, then opens and closes a tab.
Use `--settle-seconds 200` for GitHub on slow emulators. Scroll past the
opening product video area before judging whether content loaded. The
video can leave a large blank region above otherwise usable content.
With
`github-repo --compare-scripts`, the guest samples ordinary loading, then
toggles restricted loading and samples the reload every ten seconds.
The second run can reuse connections and site data. Restrictions also
change which resources are fetched. Compare the captures as observations
of the two modes. They cannot isolate JavaScript execution time. Inspect the
captures for missing content even when the worker survives.

The normal and diagnostic kernels allow an 80 MiB executable only at
`/share/system/webcore-page.elf`. Other executables retain the 32 MiB cap.
Only the diagnostic kernel logs worker exits. Use the unstripped `page.elf`
from the exact build that produced the capture. For JSC exhaustion the
top byte is the resource code (30 for structure IDs, 31 for memory), the
next 16 bits are committed heap MiB and the low 40 bits identify the call
site. Resolve the site with `addr2line -Cf -e "$WEBCORE_BUILD/page.elf" ADDRESS`.

The WebCore worker embeds DejaVu Sans and Droid Sans Fallback alongside
Selawik. WebCore selects a fallback per character cluster. FreeType and
HarfBuzz use the same font for shaping and drawing. See
`assets/fonts/webcore/` for licenses and attribution.

#### Process and network boundaries

Each HTML navigation starts a restricted page process. The kernel keeps
one copy of the worker executable for its launching task (about 65 MiB
in this build). It checks file identity, revision and size before using
the copy, discards stale data, and releases the copy when the task is
reaped. Each launch maps fresh private pages. Loader checkpoints yield
after two elapsed ticks instead of sleeping after each 64 KiB read.

With Ctrl+Shift+C enabled, HTTPS measures time from navigation through
document download and decoding. For streamed HTML it ends at the first
decoded bytes that can start the worker, while the rest continues loading.
Worker covers retiring the prior worker
and starting the new process. Render ends when the UI receives the first
surface. These numbers exclude later asset loads and display scanout.
Warnings take precedence over the timings.

Ctrl+Shift+F shows the latest and peak durations for a foreground turn,
work before painting, layout and observers, network work during painting,
link geometry, raster painting and frame comparison. Counts describe
published changes, not display refresh or scanout. Sampling is enabled
with the CPU counter and uses elapsed time rather than scheduled CPU time.
A quiet page may publish no new frames. The panel also reports the share
of the viewport rasterized and the count of cached scroll copies; these
help distinguish expensive painting from layout or network delays.

Navigation keeps the preceding surface visible with a toolbar progress
indicator. Ordinary HTTP 200 HTML GETs can start WebCore after TLS and
response-header validation while the body is still downloading. The parent
decodes identity or gzip data incrementally into a bounded 4 MiB buffer.
Checked document messages deliver up to 32 KiB, which WebCore parses in
16 KiB slices. The first body and its input can work before HTTP EOF.
The loader finishes only after HTTP framing and every gzip member's
checksum and length validate. Errors stop the worker and retain an
incomplete-download notice; a partial response never becomes a successful
document completion. POST responses, HTTP error documents and non-HTML
formats keep their complete-response path.

A quiet page waiting only for more document bytes can return unchanged
without scanning the viewport. Its polling backs off to 100 ms; new bytes
or EOF wake it immediately. Stylesheets retain bounded network slices and
normal WebCore render-blocking behavior. One document connection and up to
two resource connections can coexist, with the same certificate and
hostname checks. Set-Cookie is processed once when headers are accepted.

Images wait until the first visible frame. The parent keeps at most two
image or stylesheet requests in flight and gives the renderer a pending reply after a
short network slice. WebCore retains the loader and retries the same
request on a later turn. Downloads continue between frames, so a slow
image does not hold scrolling or input until its complete response arrives.
Page changes release these downloads. Idle authenticated connections stay
with the current worker between resource batches. The navigation connection
can serve same-origin resources and return to the next same-origin
navigation; new request headers and the usual origin, clock and expiry
checks still apply. Other idle streams are released on worker changes.
Native lazy-image intersection
observers defer offscreen images. Anonymous image redirects are bounded
to three hops and recheck CSP, HTTPS ports and public destination addresses.
JPEG and WebP feed the native decoder directly without PNG transcoding.

The worker calls WebKit::InitializeWebKit2() before constructing its WebCore page. WebCore's
DocumentWriter builds the document. The guest loader queues WebCore
SubresourceLoader objects and delivers responses through their normal
completion callbacks. JavaScriptCore runs scripts inside that worker.
The worker allows up to eight child navigation approvals per page.
Only direct child frames can fetch HTTPS documents. Requests use an
anonymous GET and accept HTML with status 200 or 400. Error documents
retain their HTTP status and pass the same embedding and policy checks.
On a 429 page, if WebCore supplied a same-origin referrer for a same-origin
child, the broker sends only the HTTPS origin and trailing slash. It omits
the path, query and cookies. No referrer is added when WebCore withheld it.
The broker checks
frame-src, then child-src and default-src when a parent policy applies.
It conservatively refuses responses with X-Frame-Options or frame-ancestors.
Duplicate or unknown embedder policies block the frame. WebCore receives
the accepted child's CSP. For require-corp and credentialless, the worker
applies require-corp and requires explicit cross-origin resource permission
for no-CORS subresources even when a frame has a named origin. A
restrictive Cross-Origin-Resource-Policy on the frame itself still blocks
embedding. Ctrl+I shows broker refusals even if HTTP status was 200.

A direct HTTPS frame served from the top document's URL origin can load
scripts and stylesheets from a public HTTPS CDN. These requests require
wildcard CORS permission or, for no-CORS requests under require-corp,
an explicit Cross-Origin-Resource-Policy of cross-origin. Other child
asset requests stay on the child's URL origin.
Child frames can receive clicks and text input but cannot submit forms
through the browser's top-level submission handler.

Frames of a page run in one guest worker. MessageChannel uses WebCore's
local port registry, so transferring a MessagePort between those frames
does not wait for an external WebKit NetworkProcess. WebCore still checks
the target origin for window.postMessage.

Script-enabled HTTPS documents use WebCore's normal origin checks.
CORS requests carry the originating document's serialized origin. The
broker accepts a wildcard response or an exact matching allowed origin.
Mismatches and duplicate permission headers are refused. Site-imposed
CSP and iframe sandbox restrictions still apply. Frames with the same
scheme, host and port can access one another unless the site imposes
further restrictions. A 429 worker receives no profile or tab storage,
and its writes never return to those stores. Its top document and direct
HTTPS children with the same nonopaque origin can share temporary local
and session storage. Their DOM cookie reads are empty and writes are
ignored. Other sandbox flags and the site's policies still apply.

Within ten seconds of a click, release or Enter, an active 429 document or a
same-origin frame may send one anonymous HTTPS data POST to the top
origin on public port 443. The broker accepts up to 64 KiB of in-memory
JSON, form-encoded, plain text or binary data. It creates the headers,
omits cookies and rejects redirects. The response must be JSON, text
or binary and fit within 512 KiB. Same-origin XMLHttpRequest can set
withCredentials, but the isolated worker has no cookies and the broker
never imports profile credentials. Ctrl+I shows frame presses, releases,
POST requests and early loader refusals. A DOM click confirms that a
trusted click reached a child window. The site's handler may still fail.
Passive listeners also report script or resource errors, unhandled promise
rejections, content policy violations and message decoding errors. These
event rows retain only a category and the top-level host. The observer
starts on a foreground tick and can miss errors during initial loading.
Early refusals show the document host to avoid logging rejected URLs.
The local QEMU rate-limit fixture tests this path with a Save button.
Ordinary data GETs from a nonopaque document to its own origin accept
XHR withCredentials and fetch credential modes. The worker sends no
profile cookies and needs no cross-origin permission for that same-origin
response. JSON and text responses are bounded to 512 KiB.
`--redirect-chain` checks two zero-body HTTPS redirects use one
connection. Add `--slow-click --late-asset` for delayed input and resource
failure cases. A same-origin data read precedes each widget submission.
Use `--rate-limit --stalled-asset` with `tests/qemu_browser_webcore.py`
to include a stalled stylesheet. A subresource with no progress for
12 seconds fails individually so WebCore can notify the page before
the 20-second loading turn expires. A resource started from an idle
frame gets that same loading allowance from the beginning of its fetch,
subject to the absolute frame deadline. Top-level downloads keep their own
timeout.

Use `--rate-limit --late-asset --slow-click` to exercise a delayed
stylesheet request and a click that queues a three-second task. On a
429 page the worker paints after dispatching mouse input before it
services queued tasks. A synchronous event handler still has to return
before WebCore can paint its changes.

Ctrl+Shift+J opens the JavaScript console. Esc closes it and Ctrl+K
clears the window history while the panel is open. It keeps 48 messages
across tabs in memory, newest first. WebCore supplies the first console
argument or exception message, main or child frame, and source host,
line and column when known. Messages are clipped to 175 ASCII characters.
Query strings and fragments are suppressed on a best-effort basis. Treat the contents as
private and untrusted. Scripts can print arbitrary text. The page worker
queues up to eight messages between paints and 96 per worker. A stalled
worker may never flush its last messages.

WebCore receives the
document's Content Security Policy with the main response. For documents
with a policy, the parent also restricts asset requests to explicit self
and exact HTTPS hosts. Script and frame sources also support literal
HTTPS paths on port 443. A trailing slash matches a directory prefix.
Escaped paths and dot segments are rejected for these matches. Styles and images follow style-src-elem, style-src,
img-src and default-src in fallback order. Anonymous script requests need
an explicit script-src-elem or script-src match, JavaScript MIME type and
a matching or wildcard CORS response. Classic no-CORS scripts, data requests, forms
and profile or tab storage remain disabled on this path. Scripts allowed
by the policy get temporary localStorage and sessionStorage within the
worker. These start empty and disappear with the document. For top-level HTTP 200 HTML with two to four nonempty
ASCII CSP fields, the broker forwards all policies in order as a comma-separated
list for WebCore to enforce together. The combined value must fit 8191 bytes.
The broker denies frames, general data and media on this path. Network images
are limited to the still thumbnails described below. Same-origin CSS files can load anonymously only if no policy
contains style-src (including style-src-elem or style-src-attr) or
default-src. This conservative test can reject harmless substrings.
Ordinary stylesheets require public HTTPS names on port 443 and a .css suffix.
Reject queries, escapes, double dots and redirects. Enforce MIME, CORS
where applicable, and the normal per-sheet and aggregate limits.

Only a narrow pair of server policies can enable anonymous external
scripts here. ScriptGrants.h recognizes one nonce-based strict-dynamic
policy and one Trusted Types policy. The fully buffered GET supplies up
to twelve literal, absolute same-origin script URLs, each with the
matching nonce. WebCore still enforces both original policy fields.
Unrecognized markup or policy syntax can leave valid scripts blocked.
The broker keeps scripts on public HTTPS with no redirects or cookies.
A delivered YouTube base module can authorize up to two additional
application module requests matching the version, active module set
and resource signature. The broker checks exact module names and
rejects arbitrary query strings. Its URL check supplements WebCore
and does not authenticate the script contents by itself.

The browser renders eligible YouTube pages with the original site scripts.
The restricted profile blocks page-initiated submissions and media
requests. The search shortcut below uses a top-level navigation.
Local silent video tests cover decoding only. YouTube playback and Google
authentication remain unsupported.

For the exact two policies above, neither has a style, image or default
source directive. A literal YouTube application stylesheet link can
carry its own nonce. It does not authorize any scripts. Only its exact
same-origin URL can expand beyond 2.5 MiB, using the remaining portion
of the existing 4 MiB CSS budget. Its wire limit stays at 2.5 MiB.
Both broker and worker charge the decoded length. Both must be updated.

The restricted profile receives at most one bundle larger than 4 MiB.
It leaves the reusable cache before WebCore receives the body. The loader
and its live script client still own the source and its normal decoded-data
timer. This prevents the 8 MiB cache repeatedly discarding a live source as
other resources arrive. A later request still needs a grant and budget.
The reusable cache and worker heap limits are unchanged.

For a verified www.youtube.com document with the recognized base script,
the broker examines at most 256 candidate records and packs up to 96
distinct still-image URLs into 8 KiB. It factors out the two fixed HTTPS
prefixes and keeps an origin tag with each offset. The complete suffix
must match a URL in this document. Records can share identical sqp values.
The path, selector and signed tail must belong to the very same record.
The i.ytimg.com /vi/ grammar requires
an 11-character ID, a named JPEG path and an optional sqp and rs pair.
At most 52 portrait stills, two numbered chapter stills and 18 fixed-size
yt3.ggpht.com avatars can qualify. Avatar names use a bounded token with
an optional ytc/ prefix. A scheme-relative avatar resolves to HTTPS.

After base script delivery the broker permits at most 40 anonymous
public still requests. It rejects redirects and requires HTTP 200 plus
JPEG, PNG or WebP. Each lane reserves 128 KiB for a video still or
32 KiB for an avatar before it opens a connection. A signed oar2.jpg
portrait can use up to 144 KiB. The extra margin requires a fixed-length,
uncompressed JPEG with matching length. Both lanes together
have a 3 MiB document budget. Failed and cancelled attempts retain their
entire reservation. A successful transfer releases the unused portion
once, keeping the larger of the encoded and decoded byte counts.
WebCore enforces both original CSP fields.

The restricted app profile advertises idle callbacks, runs resize
observers, and disables the Cache API because the ephemeral WebCore port
has only a rejecting provider. Media preloading is disabled for this
profile and the worker drops media requests before queuing them.
The JavaScript icon loader can request versioned SVGs over anonymous
CORS from fonts.gstatic.com/s/i/ and www.gstatic.com/youtube/img/icons/web/.
Require the verified top-level YouTube policy pair, delivered base script,
fixed YouTube icon families, bounded name and version, and a supported
pixel size. Allow at most 40 requests of 16 KiB each, totaling 640 KiB. Require a public
address, no redirects, HTTP 200 and SVG MIME. Enforce CORS and reject
response policy headers, query strings, escaped paths and fragments.
These responses never enter the streaming data path.

For a scrolled document on this policy path, bound the search input
rectangle to the viewport and hit-test its overlap with anchors. Clip
the reported link when the input is in front. On stationary turns
WebCore may run pending idle callbacks before the paint deadline.
An isolated rendering update advances WebCore's normal document steps.
For the restricted app profile only, pending idle work, a scheduled render
or a timer due in 100 ms can request a 32 ms check on an unchanged frame.
The document has 96 such checks. Quiet frames then use ordinary backoff.
The active turn and network deadlines stay in force.

Enter in a focused top-level YouTube search field can trigger a browser
shortcut. Only fully buffered eligible pages qualify. The UI tracks up to
128 printable ASCII characters since the last click or replacement.
It preserves them across pixel replacement in that document. The worker
checks for matching visible text and no meta CSP. The browser checks the
physical Enter event and byte-for-byte equality again, then constructs
a fixed same-origin results URL with percent encoding. It accepts no
worker-supplied destination, hidden form values, cross-origin redirects
as a form target or background submission. Use Ctrl+A before replacing
an existing query. Cursor movement can invalidate the shortcut until
the next replacement. Autocomplete, API requests and media stay disabled.

A versioned PageWire request negotiates large script delivery for
validated documents. Update the browser and WebCore worker together.
Wire scripts still fit a 4 MiB lane. One matching late application
module may expand to 10 MiB, within 12 MiB total decoded scripts for
this policy path across paints. A failed inflation exhausts the budget.
The broker validates gzip before delivery. The worker separately checks
the document allowance and its resource memory threshold, receives
checked chunks up to 512 KiB into a temporary vector and transfers
ownership to SharedBuffer. The worker heap and watchdog are unchanged.

The first mapped frame can cancel a deferred script hint after its
matching first script under the document policy list. No
download may have started. The rejected request still counts against
the request budget, and a later request gets a fresh policy check.
Active pairs still require a matching response or explicit discard.

When the fixed
buffer has room, Browser appends a separate `img-src data: blob:` policy
to reject network images before they enter the worker queue. A deferred
image can otherwise delay a parser-blocking script until the worker times
out. All server restrictions remain in force. If space runs out, Browser
sends the full list unchanged and the broker still rejects network images.
These pages use the
verified GET buffer so a worker failure before first paint can recover once
without replaying the request. Pre-combined, empty, excess, oversized and
non-ASCII policy fields keep scripting and external assets disabled. Local GLib
resources are denied.

Browser owns HTTPS, history and the cookie jar. It compares each asset
with the final document origin. Cross-origin embeds require HTTPS port
443 and a public IPv4 destination checked after resolution. WebCore
accepts no-CORS image, stylesheet and classic script loads. For CORS
requests the anonymous broker sends Origin `null`. Data requests use
GET and require application/json or text/plain with a single wildcard
Access-Control-Allow-Origin header. The browser supplies its own headers.
Preflight, credentialed requests and arbitrary methods are unsupported. Asset
requests omit cookies, ignore Set-Cookie, reject redirects and require a
matching media type. If an otherwise eligible script response carries a
single supported CSP header, the broker forwards it with the script to
WebCore. The embedding page keeps its own policy. The broker rejects
ambiguous policies and counts the forwarded header against the script
size limit. Each document can request up to 160 assets.
The guest skips speculative preload, modulepreload and prefetch hints
to leave the bounded request queue available for actual dependencies.
JavaScript remains enabled subject to site policy. Module tags, static
imports and dynamic imports fetch on demand. Queued stylesheets take
precedence over script requests. Once the heap
has committed 192 MiB of the 256 MiB allowance the worker declines
additional script resources to leave space for rendering.
Adjacent images, stylesheets or scripts of the same request type can use
two independent TLS connections. The broker advances both cooperatively
and delivers the results in document order. Data requests remain serial.
The first paint shares the initial four-resource budget with navigation.
An embedded document waits until the parent publishes its first frame.
The next foreground update resumes the queue.
The browser parses its bundled roots once per process. Verification of
the server certificate and hostname still runs on each new connection.
Completed asset requests can extend the initial 45-second timeout up to
120 seconds overall. When the network queue empties on an HTTP 429
page, the UI gives the next foreground turn the kernel's 12-second
WebCore allowance. Other quiet pages keep the seven-second UI timeout.
The kernel limit remains in effect for every worker.

Before entering the sandbox the page worker samples UTC and monotonic
time together. The worker advances the sample with monotonic time for
JavaScript Date.now(). If UTC is unavailable, elapsed time starts at the
Unix epoch. The TLS broker still requires a valid system clock.
On HTTP 429 pages the worker checks elapsed time between tasks after
first paint. After 50 ms it can publish a frame before processing more
script tasks or fetching additional assets. It finishes any in-flight
resource pair first. A single long-running script can still time out.
Run the local fixture with `--rate-limit --slow-frame` to check UTC,
a visible paint between consecutive 8.5-second and 5-second tasks,
and two clicks followed by anonymous requests.

After an interactive page with a policy loses its worker before or after first paint,
the UI can retry the most recently buffered document once with scripts
disabled. It reuses the HTML, discards pending input and keeps the history
position. External assets may be fetched again. Starting a navigation
invalidates the recovery buffer.
The software view requests images eagerly, paints
synchronously and passes SVG image responses to WebCore.
The WebCore browser accepts up to 4 MiB of HTML after decompression.
The UI reuses its frame buffer for gzip scratch space while fetching.
It checks each gzip member and retries a failed top-level GET once with
identity encoding on a new connection. Oversized responses and POSTs
do not trigger this retry. The first two 512 KiB chunks of HTML can
travel in shared mappings. Any remaining bytes use datagrams.
Ordinary scripts can use up to 4 MiB. Ordinary external stylesheets can use up to
2.5 MiB on the wire and after gzip expansion. A worker shares a 4 MiB
decoded CSS allowance across stylesheets, imports, repaints and frames.
Both endpoints check the remaining allowance before handing CSS to WebCore.
A failed CSS inflation costs its full output allowance in the browser, even
on a late checksum error. Parallel downloads share the remaining budget in
delivery order. The existing 512 KiB IPC chunks and script buffers are reused.
The worker also skips new external CSS at the 192 MiB heap threshold.
Encoded images can use up to 2 MiB; buffered data responses remain capped at 512 KiB. Native JPEG and WebP decoding is bounded to four megapixels and 4096 pixels per dimension.
Anonymous binary data GETs can stream up to 64 MiB in bounded chunks.
The broker coalesces around 16 KiB before handing data to WebCore.
XHR receives incremental progress, and abort closes the download.
Binary gzip streaming is currently unsupported. Pending asynchronous
data requests wait until the page has published its first paint.
Byte-backed Blobs support type, size, slicing and same-origin object URL
reads through a process-local registry. File-backed blobs and IndexedDB
temporary-file export remain unavailable. Blob storage is bounded by the
worker heap budget and a 64 MiB limit per registered byte buffer. The worker normally checks for visual changes
after four resources.
A stationary viewport processes up to four resources between paints.
The elapsed-time budget remains active while preparing the next paint. A scroll
during a batch lets the worker finish the current pair and paint before
fetching more resources. Active frames request another update after
16 ms. Unchanged frames progressively back off to 1.5 seconds.
The parent offers each resource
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
DOM and paints only the viewport. WebCore routes primary mouse presses
and releases over an iframe through the main view's event handler. Each
transition uses its own viewport coordinates. A release can arrive while
the worker is painting the press. The UI retains it for the next update.
The top document still uses elementFromPoint and HTMLElement.click()
for non-link activation. Continuous pointer motion inside pages and drag
gestures are unsupported.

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
A clicked top-level single-address email input can also be edited. WebCore
handles selection, validation, cancellable beforeinput and input events.
Each edit rechecks focus and the disabled and read-only state after keydown.
Email inputs do not activate the Enter search shortcut. The browser still
rejects password input and restricted form submission. A visible identifier
field alone does not establish support for account authentication.
The local HTTPS test in `tests/qemu_browser_boundary.py` checks both
sides of this boundary. A fictitious identifier can be edited in the
restricted two-policy profile. A local submit event can run, but the
server must see only its initial navigation. The attempted frame, two
credentialless probes and form must not reach that server. No address
is included in a request. The ordinary same-origin GET control in
`tests/qemu_browser_email.py` exercises an unrestricted profile.

Backspace, left and right arrows, Ctrl+A and short ASCII pastes work
through the foreground worker. The queue holds 64 bytes. Enter in a
single-line field and submit buttons can navigate to a same-origin
HTTPS GET or URL-encoded POST. WebCore runs form validation, the submit event and form data
serialization. The parent independently checks the origin.
Ordinary script-enabled pages can also request same-origin automatic GET
navigation and URL-encoded POST forms, with up to three consecutive hops.
POST bodies remain capped at 495 bytes. Restricted policy pages do not
gain automatic POST permission.
The manual submission handler rejects restricted pages and documents
containing password or file inputs or HTTP-equivalent metadata, except
for Content-Type encoding declarations. The encoded POST body
is limited to 495 bytes. The broker rejects POST redirects. File upload,
password entry and input methods remain unsupported.

Run the disposable local HTTPS checks with a built browser and worker.
From the repository root use `python3 tests/qemu_browser_email.py` for
keyboard input, cancelled edits, dynamic read-only state, restricted Enter
and ordinary GET navigation. Use `python3 tests/qemu_browser_silent.py`
with a local libx264-capable FFmpeg to create synthetic silent pictures.
The latter checks regular and fragmented H.264 MP4 files, a real click,
motion, pause, seek, resume, completion, CSP and anonymous CORS. The
decoder receives complete files. MediaSource, VP9 and YouTube streaming
are unavailable. For visible video, disjoint raster damage uses one
bounding clip to keep scaled video sampling consistent through the last
frame. Use `python3 tests/qemu_browser_frames.py` to time 20 callbacks
on a clean surface and `python3 tests/qemu_browser_unicode.py` to check
lazy reads of a large non-ASCII source. All of these tests use temporary
certificates and loopback listeners.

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
32-cookie jar. The encrypted profile also stores up to 24 bookmarks and
five explicitly saved tab addresses. Addresses include query strings.
Saving an empty window clears the tab list. Opening a saved address sends
a new GET request only after a click. Form bodies and session cookies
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
with a fresh frame identifier and the origin policy described above. It uses WebPage's main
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
channel and serves the restricted loader. Workers cannot write to the
profile cookie jar, import keys or inject bundles. A standalone WebKit
UIProcess and NetworkProcess still require integration.

Run `make webkit-service-link-report` separately to retain WebProcessPool,
NetworkProcess, NetworkConnectionToWebProcess, SWServer and
WebSWServerConnection constructors. It also checks page creation,
network initialization, job scheduling and registration lookup. Each
entry point has its own list of missing symbols. Network and service worker
checks link the Soup storage session and cookie jar separately from the
renderer, which has no access to the server cookie jar. The command fails while dependencies
remain unresolved. Constructor
linkage alone does not exercise process launch, registration, worker
execution or fetch interception.

The structure heap reservation for the interpreter is 8 MiB inside the private mapping budget. The browser polls every 750 ms after four unchanged frames and every 1500 ms after eight. Input and queued resources bypass the quiet delay.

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
optimizes most code for size. The generated C-loop dispatch unit uses
`-O2`. Selected parser, interpreter, GC and runtime units use `-O3`.
The dispatch and selected unified sources have a 64 KiB stack frame
check. Rebuild existing interpreter archives with
`make webkit-jsc-source` to pick up these changes.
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
a test-only webcontent child over ordinary IPC. It checks Intl, forces a
runaway script to hit the kernel deadline, checks a 64 MiB allocation fails,
then opens Browser Lab in a fresh process. The desktop browser accepts HTTPS only.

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

### Legacy reader test limits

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
