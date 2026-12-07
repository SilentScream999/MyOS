musl 1.2.5, MIT and notices retained in individual files.
Source: https://musl.libc.org/releases/musl-1.2.5.tar.gz
SHA-256: a9a118bbe84d8764da0ea0d28b3ab3fae8477fc7e4085d90102b8596fc7c75e4

Unmodified math routines, bsearch and pure UTC calendar helpers used by the
video decoder. Headers are retained for their private freestanding compilation.
No musl process startup, TLS, allocator, thread implementation or syscall wrappers
are linked. sources.mk records the complete compiled subset. Generated
obj/include/bits headers come from the upstream x86-64 configure/build.
Imported using tools/vendor_video_codecs.py; see user/video/video.mk and COPYRIGHT.
