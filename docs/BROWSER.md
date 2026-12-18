# Browser on dev/browser

## Build and run

Use the normal x86-64 WSL/Linux build environment with Clang and the host C
development headers. The parser C translation units use the host's declarations.
The browser links statically with WyzarOS code. No host libc, WebKit, network
downloads or newly installed packages are needed to build it.

```sh
make -j6 browser-image
python3 tools/browser_audit.py
make -j6 test-browser test-https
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
200 HTML or plain text responses up to 512 KiB with identity encoding. It
limits displayed text to 192 KiB, link storage to 96 KiB, runs to 4096 and
layout fragments to 8192. The glyph atlas is printable ASCII. Unsupported
characters use substitutes. Text areas, password entry, cookies, scripts,
external styles, embedded media, images beyond alt text, in-page anchors and
form submission are outside this version. Use public documents for testing.
There is no browser-specific sandbox or account sign-in support.

## Architecture and WPE feasibility

The app reuses the existing IPv4, DNS, socket, mbedTLS and HTTP framing code.
The page sink keeps data private until a complete verified response arrives.
The HTML tokenizer uses libxml2 2.15.4 SAX callbacks and denies external
resources. Only offsets into bounded text and link storage survive parsing.
The application renders fragments using the system glyph advances, with
identical geometry for clicks and drawing. A private 8 MiB heap supplies
the parser. No new kernel ABI was needed for the reader.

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
| Target runtime | Freestanding applications have project-specific C headers and no complete C++ standard library. Establish a target sysroot, allocator, error reporting, time and local storage for threads. Link a small C++ library without host symbols. |
| Threads and mappings | SYS_USER_ALLOC retains private pages until exit. Add tested map, protect and unmap semantics, TLS, synchronization and joinable user threads. Verify process isolation and failure rollback in QEMU before expanding permissions. Keep JIT disabled initially. |
| Process boundaries | Spawn and wait exist. WPE needs bidirectional IPC, a GLib event loop, descriptor lifetimes and buffer sharing. Verify two child processes can exchange a frame and recover from peer exit. |
| Text and data | Build ICU, FreeType, HarfBuzz, full libxml2, SQLite and zlib for the target. Test font shaping against a bundled font. Host font tools do not satisfy the target dependencies. |
| Networking | GLib/GIO, libsoup 3, TLS backend and certificate integration need a socket and polling compatibility layer. Keep the current verified reader working separately. |
| Rendering | Port JPEG, PNG, WebP, libepoxy and xkbcommon. Evaluate the WPE headless backend and a Wyzar display adapter. Verify buffer presentation and input without depending on a Linux desktop. |
| Optional features | Evaluate crypto, accessibility, Wayland, DRM and GStreamer according to the selected options. Delay multimedia until a minimal web process can display local HTML. |

A full WPE build and live JavaScript, Gmail and streaming compatibility remain
unverified. The target header probes show why compiling a host WPE binary
would not test the native OS port.
