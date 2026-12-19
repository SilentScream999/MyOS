# musl helpers for the JavaScriptCore guest runtime

These files come from [musl 1.2.5](https://git.musl-libc.org/cgit/musl/tree/src?h=v1.2.5)
under the [musl license](../COPYRIGHT). The math routines use the existing
libm headers and data in the parent directory. The port uses the compiler
count-leading-zeros intrinsic in src/math/fma.c and the public time header
in src/time/__secs_to_tm.c. The subdirectory keeps these extra objects out
of the general math library. Only JSC targets link them.

The guest also builds the musl single-precision logarithm, truncation,
remainder and UTC date helpers. The private time header in
`__tm_to_secs.c` is replaced by the public header and the two internal
prototypes it uses. Both local and UTC conversions use the guest's UTC
clock. We omit the private weak alias for dremf. These helpers do not read host timezone files.
