# Browser rendering and desktop composition

[Browser build and tests](BROWSER.md) cover the browser and its isolated
WebCore process. The guest compiles the selected sources statically via
[user/browser/graphics.mk](../user/browser/graphics.mk). To change or relink
the libraries, edit the sources in a fresh checkout and run
`make -j6 browser-image`. The browser package includes the license notices
in its data directory.

## Frame and input paths

* WebCore keeps a writable software Cairo backing for the viewport.
  WebKit damage rectangles remain disjoint rather than widening to one
  bounding rectangle. A rendering opportunity with no pixel invalidation
  preserves the backing without rasterizing it. Its scroll callbacks move
  reusable pixels and repaint exposed strips; WebKit invalidates fixed and
  sticky objects separately. Resize, uncertain damage and explicit
  verification updates repaint fully. Publishing copies the complete
  backing into a separate immutable frame. The fixture browser compares
  cached raster output byte for byte with a fresh full repaint.
  Pixman uses its SSE2 backend and the JPEG codec uses SSE2 decoding.
  The Gaussian blur filter uses a bounds-checked SSE2 four-channel loop
  with exact integer averaging on x86-64. Unsupported layouts and alpha-only
  filters retain the upstream scalar path. The filter compilation unit
  favors speed (-O3); other engine units retain size optimization.
  The host test compares both edge modes, horizontal and vertical strides,
  unaligned buffers and exact output against a scalar convolution.
  Each foreground page worker can also retain two exact blur results,
  bounded to 6 MiB of input and 6 MiB of output per entry. The key includes
  every input byte, dimensions, kernel sizes, alpha mode and edge mode.
  A change recomputes the filter. Image-only SSE2 equality checks avoid a
  byte-at-a-time scan. Capacity grows in bounded steps and is reused across
  changing rectangles. Allocation failure or a larger image bypasses caching.
  The performance panel reports cache hits and misses. Pixel verification
  disables this memo for the independent full repaint. The fixture option
  --blur-benchmark omits that verification overhead; --uncached-blur
  disables the memo for a comparison run.
  WebCore paints the viewport into a software Cairo surface. The UI
  publishes an immutable window with WIN_PUBLISH. The desktop compositor
  can use GPU blits or rendering on supported hardware and falls back to
  software. A CPU status update damages only the bottom strip. Reusing
  a snapshot includes the preceding update to account for double buffering.
  The Intel render engine also uses this combined range for upload when
  its staging cache matches the reused slot's prior revision, allocation,
  byte count and retirement epoch. A cache miss requires a full upload.
  At 900 × 604 pixels a repeated 26-row status change uploads 93,600
  bytes on a match. A full upload takes 2,174,400 bytes.
* On supported Intel hardware the browser submits the WebKit viewport
  as a separate opaque BGRA texture via SYS_VIDEO_PRESENT. The compositor
  draws it at native size between the toolbar and status bar, preserving
  the right strip for the scrollbar. The kernel checks the read-only
  source and snapshots it before returning. Only the compositor submits
  GPU commands. This accelerates page composition. Cairo still rasterizes
  text and page content. Oversize viewports, resizing, an unavailable
  render queue and a stalled publication use software composition.
* The software graphics test binds a dedicated BGRA frame to PortableGL for a color clear
  through libepoxy. The software adapter translates the supported GL tokens
  and bounds vertex storage to 256 vertices. It disables depth and stencil.
  The guest test checks a scissored clear pixel by pixel. The exposed calls
  cover color clear, viewport, scissor state and error reporting only.
  There is no EGL, GPU driver, shader compiler or general OpenGL context.
* The UI copies completed read-only child frames with Pixman and falls
  back to a plain copy when needed. Pixman uses the portable C pipeline.
  The build disables thread-local storage and enables the release's SSE2
  backend on x86-64. Other SIMD backends remain disabled. It omits the PIXMAN_DISABLE
  diagnostic. The port supplies pixman-config.h and the version header.
* Cairo scales standalone images using bilinear filtering. Opaque images
  use their existing buffer. For transparent images the UI premultiplies
  the channels in a temporary mapping to preserve the decoded source.
  The guest test checks pixels, alpha blending and destination stride.
  The base Cairo sources come from the release's src/meson.build list.
  Local config.h and cairo-features.h select image surfaces and user fonts.
  Each process uses Cairo on its foreground thread. There is no X11 or Wayland dependency.
* The math subset comes from musl src/math, src/internal/libm.h and the
  generic fp_arch.h. The port uses private trig aliases and local x86-64
  helpers in graphics.c for square roots, absolute value and atan2.
* The libwpe backend converts translated Wyzar keyboard input to XKB
  keysyms and back using libxkbcommon's keysym and UTF conversion sources
  and tables. Unmapped special keys keep their native handling. Raw device
  mapping, layout compilation and compose sequences are outside this port.

The libepoxy files use the upstream generator and registry reduced to the
seven calls handled by [softgl.c](../user/browser/softgl.c). The port
retains global dispatch thunks and provides a static resolver. To compare
the generated files against an unpacked source release, run
`python3 tools/generate_browser_epoxy.py --check /path/to/libepoxy-1.5.10`.
Omit `--check` to regenerate them after editing the command list.

## Source archive checksums

The release archives below supplied the sources imported on 2026-12-18.
Only the selected sources, headers and notices are vendored.

| Archive | SHA-256 |
| --- | --- |
| [Cairo 1.18.4](https://cairographics.org/releases/cairo-1.18.4.tar.xz) | `445ed8208a6e4823de1226a74ca319d3600e83f6369f99b14265006599c32ccb` |
| [Pixman 0.44.2](https://cairographics.org/releases/pixman-0.44.2.tar.gz) | `6349061ce1a338ab6952b92194d1b0377472244208d47ff25bef86fc71973466` |
| [libepoxy 1.5.10](https://deb.debian.org/debian/pool/main/libe/libepoxy/libepoxy_1.5.10.orig.tar.gz) | `a7ced37f4102b745ac86d6a70a9da399cc139ff168ba6b8002b4d8d43c900c15` |
| [PortableGL 0.101.0](https://codeload.github.com/rswinkle/PortableGL/tar.gz/refs/tags/0.101.0) | `03cb2e1b4552a66d4d42c71f4f6c444dfe9c80e330932e90baaef5be8333e90f` |
| [libxkbcommon 1.7.0](https://xkbcommon.org/download/libxkbcommon-1.7.0.tar.xz) | `65782f0a10a4b455af9c6baab7040e2f537520caa2ec2092805cdfd36863b247` |
| [musl 1.2.5](https://musl.libc.org/releases/musl-1.2.5.tar.gz) | `a9a118bbe84d8764da0ea0d28b3ab3fae8477fc7e4085d90102b8596fc7c75e4` |
