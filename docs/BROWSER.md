# Browser on dev/browser

## Build and run

Use the normal x86-64 WSL/Linux environment with Clang and C development
headers. The browser and runtime probe also use GNU C++ headers, tested with
libstdc++ 11. The browser and both test executables link statically. The libraries
are vendored and the build does not link Linux runtime binaries.

```sh
make -j6 browser-image
make -j6 test-browser-runtime
python3 tools/browser_audit.py
make -j6 test-browser test-https test-user-memory test-physical-pages test-wiz
python3 tests/qemu_browser_test.py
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
The TLS suite runs against local ephemeral certificates in a separate test ISO.

## Using the browser

Launch Browser from Start or use the command above. For HTTPS the system
needs working networking, hardware entropy and [confirmed UTC](SECURE_PLATFORM.md).
A bare hostname defaults to HTTPS. Click a reader link to follow it.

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
Text areas, password entry, cookies, scripts,
external styles, embedded media, inline images beyond alt text, in-page anchors and
form submission are outside this version. Use public documents for testing.
There is no browser-specific sandbox or account sign-in support.

## Runtime and mappings

Browser 0.5 requires package ABI 42. Applications using IPC messages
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
each worker with a 256 KiB stack and a 4 KiB guard. Workers run cooperatively.
Yield, contended locks, condition waits, sleeps and joins can reschedule.
CPU-bound code must yield explicitly. A blocking kernel call stalls the group.
Monotonic waits have millisecond resolution. The scheduler sleeps the task
when only timers can wake it. A worker can use 32 pthread keys, 32 emulated
TLS variables aligned up to 16 bytes and 32 C++ thread-local destructors.
Detached stacks are reclaimed after switching to another stack.
Use the headers and flags from `user/browser/ports.mk`, `probe.mk`,
`engine.mk` and `foundation.mk`.

The optional C++ adapter implements the GNU thread hooks needed for the
probe, including join, mutexes, condition variables and steady-clock waits.
The probe instantiates string, vector and atomic templates. It also tests
Clang's `-femulated-tls`, global constructors, local static guards,
detached workers and thread-local destruction. The runtime keeps up to
128 exit handlers. Exceptions, RTTI, native ELF TLS and a complete standard library
remain unsupported. Throwing allocation or thread-creation failure aborts
the application. The C interfaces can report resource errors to the caller.

The host VM test injects low-memory failures and checks rollback, isolation
and ownership cleanup. The runtime target builds a separate read-only ISO,
starts a ring-3 probe in QEMU, and reads its result from guest memory.
The probe tests page permissions and reuse, joins, mutex contention,
thread-local values, timers, gzip bounds and corruption, PNG, JPEG and WebP pixels,
SQLite rollback, nonblocking UDP, GLib event delivery, normalization,
combining marks and clipped antialiased pixels. The probe never ships
in the USB image.

The browser SDK accepts IPv4 TCP and UDP sockets with `SOCK_NONBLOCK`.
It converts endpoint byte order and maps native errors to worker-local
`errno`. The adapter supports client connections, binding, endpoint
queries, connected send/receive, shutdown and close. Its `read` and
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
| [libsoup](../third_party/libsoup/WYZAR.md) | Request header construction and response validation for HTTP/1.x. |
| [SQLite](../third_party/sqlite/WYZAR.md) | Single-threaded, memory-only VFS exercised in the probe. Disk paths, dynamic extensions and WAL are disabled. Browser history is still tab-local. |
| [GLib](../third_party/glib/WYZAR.md) | Selected core APIs for strings, Unicode, collections, threads, queues, timers and main contexts. The browser dispatches each active HTTPS step through an idle source on a private context. |
| [GObject and GIO](../third_party/glib/WYZAR.md) | Types, object lifetime, signals, list models, cancellation and memory streams. The reader writes HTTPS bodies through a fixed-capacity GMemoryOutputStream. |
| [libffi](../third_party/libffi/WYZAR.md) | Static x86-64 call marshalling for GObject. No executable allocation. |
| [ICU4C](../third_party/icu/WYZAR.md) | UTF-8 and UTF-16 conversion, case properties and bidirectional text runs from embedded Unicode tables. |
| [HarfBuzz](../third_party/harfbuzz/WYZAR.md) | OpenType shaping on the UI thread using the embedded Selawik font. |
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

The browser resolves names with Wyzar DNS and uses GInetAddress and
GInetSocketAddress to construct an IPv4 TCP endpoint. Nonblocking
GInputStream and GOutputStream subclasses carry mbedTLS traffic. Download
owns and polls the socket, handles redirects and checks the clock, host
and certificate chain. libsoup builds the request headers. Before a body
or redirect is accepted, the existing strict parser and libsoup must agree
on status, framing and any declared length. The separate download tool
continues to use its native transport. There is no proxy or HTTP/2 support.

## Process messaging

The [native IPC interface](../APIDocs/Syscalls.md) launches a child with
two independent queues. Each direction can hold two messages of up to
2048 bytes each. The kernel validates the sender's relationship to the
peer and the caller's pages. A short receive leaves the message queued.
The reader itself remains single-process.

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
The HTML tokenizer uses libxml2 2.15.4 SAX callbacks and denies external
resources. Only offsets into bounded text and link storage survive parsing.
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
The current reader is its own implementation. It does not run WebCore,
JavaScriptCore or the WPE process model. Its libxml2 build only includes
the HTML tokenizer configuration used here. WPE requires a broader build.
The browser chrome, tab lifecycle and window input can be reused, but a WPE
view should own its own page fetching, history, event delivery and rendering.

The following audit covers the direct requirements visible in
[OptionsWPE.cmake](https://github.com/WebKit/WebKit/blob/main/Source/cmake/OptionsWPE.cmake)
and the [native ABI](../APIDocs/Syscalls.md). It is a starting inventory.
A full transitive dependency graph depends on a pinned WebKit revision and
port options. Run `python3 tools/browser_audit.py` to probe the native SDK.
A header check does not establish runtime compatibility.

| Area | Gap and next test |
| --- | --- |
| Target runtime | Replace remaining host declarations with a complete target sysroot and extend C++ ABI coverage for the engine. |
| Threads and mappings | Design preemption, address-space lifetime and TLB invalidation across CPUs before running workers in parallel. Keep JIT disabled. |
| Process boundaries | Add kernel readiness notifications, handle passing, frame recycling and renderer crash recovery. |
| Text and data | Add ICU break iteration and collation, fallback fonts and full libxml2. Add SQLite file locking and persistence separately. |
| Networking | Extend direct GIO streams to GSocket, asynchronous GResolver and SoupSession. Implement GTlsBackend integration for these APIs. |
| Rendering | Port libepoxy and xkbcommon. Evaluate the WPE headless backend and a Wyzar display adapter. Verify buffer presentation and input without depending on a Linux desktop. |
| Optional features | Evaluate crypto, accessibility, Wayland, DRM and GStreamer according to the selected options. Delay multimedia until a minimal web process can display local HTML. |

A full WPE build and live JavaScript, Gmail and streaming compatibility remain
unverified. The target header probes show why compiling a host WPE binary
would not test the native OS port.
