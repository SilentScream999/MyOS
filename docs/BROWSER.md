# Browser on dev/browser

## Build and run

Use the normal x86-64 WSL/Linux environment with Clang and C development
headers. The optional runtime probe also uses GNU C++ headers, tested with
libstdc++ 11. Both ELFs link statically against WyzarOS code. The libraries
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
200 HTML, plain text and standalone PNG responses with identity or gzip
encoding. Both transferred and decompressed bodies are capped at 512 KiB.
PNG decoding permits up to 1,048,576 pixels and 4096 per dimension.
The reader
limits displayed text to 192 KiB, link storage to 96 KiB, runs to 4096 and
layout fragments to 8192. The glyph atlas is printable ASCII. Unsupported
characters use substitutes. Text areas, password entry, cookies, scripts,
external styles, embedded media, inline images beyond alt text, in-page anchors and
form submission are outside this version. Use public documents for testing.
There is no browser-specific sandbox or account sign-in support.

## Runtime and mappings

Browser 0.2 requires package ABI 42. The private mapping syscall reserves
a 32 MiB range per address space at 1 TiB, separate from ELF data, stacks,
the existing allocation arena and borrowed GUI surfaces. Mapping sizes
round up to 4 KiB. Pages start zeroed. The kernel requires NX and allows
no user access, read only or read/write. Release returns data frames to the
physical allocator. The 18 page-table frames remain until process exit.
Overlaps with a pre-existing top-level slot fail. There is no fixed-address,
shared, file-backed or executable mapping support. The kernel relies on
one active task per address space.

The user runtime provides up to 15 joinable workers plus the initial thread,
each worker with a 256 KiB stack and a 4 KiB guard. Workers run cooperatively.
Yield, contended locks, condition waits, sleeps and joins can reschedule.
CPU-bound code must yield explicitly. A blocking kernel call stalls the group.
Monotonic waits have millisecond resolution. The scheduler sleeps the task
when only timers can wake it. Up to 32 pthread keys and 32 trivially
destructible, at most 16-byte-aligned emulated TLS variables are supported.
Use the C headers and flags from `user/browser/ports.mk` and `probe.mk`.

The optional C++ adapter implements the GNU thread hooks needed for the
probe, including join, mutexes, condition variables and steady-clock waits.
The probe instantiates string, vector and atomic templates. It also tests
Clang's `-femulated-tls`. This is a limited ABI-specific subset. Detached
threads, exceptions, RTTI, native ELF TLS and a complete standard library
remain unsupported. Throwing allocation or thread-creation failure aborts
the application. The C interfaces can report resource errors to the caller.

The host VM test injects low-memory failures and checks rollback, isolation
and ownership cleanup. The runtime target builds a separate read-only ISO,
starts a ring-3 probe in QEMU, and reads its result from guest memory.
The probe tests page permissions and reuse, joins, mutex contention,
thread-local values, timers, gzip bounds and corruption, PNG pixels and
SQLite rollback. The probe never ships in the USB image.

| Library | Native scope |
| --- | --- |
| [zlib](../third_party/zlib/WYZAR.md) | In-memory deflate and inflate. The browser enables gzip for page requests. File downloads still request identity encoding. |
| [libpng](../third_party/libpng/WYZAR.md) | Fixed-point, memory-only decoder. The browser protects completed image buffers read-only and releases them on navigation or tab close. |
| [SQLite](../third_party/sqlite/WYZAR.md) | Single-threaded, memory-only VFS exercised in the probe. Disk paths, dynamic extensions and WAL are disabled. Browser history is still tab-local. |

## Architecture and WPE feasibility

The app reuses the existing IPv4, DNS, socket, mbedTLS and HTTP framing code.
The page sink keeps data private until a complete verified response arrives.
The HTML tokenizer uses libxml2 2.15.4 SAX callbacks and denies external
resources. Only offsets into bounded text and link storage survive parsing.
The application renders fragments using the system glyph advances, with
identical geometry for clicks and drawing. A private 8 MiB heap supplies
the parser and decoder workspaces. Decoded pixels use separate mappings.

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
| Target runtime | Replace remaining host declarations with a complete target sysroot, extend C++ ABI coverage and test dynamic initialization. |
| Threads and mappings | Design preemption, address-space lifetime and TLB invalidation across CPUs before running workers in parallel. Keep JIT disabled. |
| Process boundaries | Spawn and wait exist. WPE needs bidirectional IPC, a GLib event loop, descriptor lifetimes and buffer sharing. Verify two child processes can exchange a frame and recover from peer exit. |
| Text and data | Build ICU, FreeType, HarfBuzz and full libxml2 for the target. Test font shaping against a bundled font. Add SQLite file locking and persistence separately. |
| Networking | GLib/GIO, libsoup 3, TLS backend and certificate integration need a socket and polling compatibility layer. Keep the current verified reader working separately. |
| Rendering | Port JPEG, WebP, libepoxy and xkbcommon. Evaluate the WPE headless backend and a Wyzar display adapter. Verify buffer presentation and input without depending on a Linux desktop. |
| Optional features | Evaluate crypto, accessibility, Wayland, DRM and GStreamer according to the selected options. Delay multimedia until a minimal web process can display local HTML. |

A full WPE build and live JavaScript, Gmail and streaming compatibility remain
unverified. The target header probes show why compiling a host WPE binary
would not test the native OS port.
