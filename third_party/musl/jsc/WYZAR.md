# musl helpers for the JavaScriptCore guest runtime

These files come from [musl 1.2.5](https://git.musl-libc.org/cgit/musl/tree/src?h=v1.2.5)
under the [musl license](../COPYRIGHT). The math routines use the existing
libm headers and data in the parent directory. The port uses the compiler
count-leading-zeros intrinsic in src/math/fma.c and the public time header
in src/time/__secs_to_tm.c. The subdirectory keeps these extra objects out
of the general math library. Only JSC targets link them.
