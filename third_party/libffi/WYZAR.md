# libffi 3.4.8

Source subset from [libffi 3.4.8](https://github.com/libffi/libffi/releases/download/v3.4.8/libffi-3.4.8.tar.gz).
Archive SHA-256 `bc9842a18898bfacb0ed1252c4febcc7e78fa139fd27fdc7a3e30d9d9356119b`.
See [LICENSE](LICENSE).

The target is x86-64 using the SysV calling convention. The upstream
x86-64 dispatcher also references the Win64 calling convention helpers.
The browser links the static calling code for GObject marshalling. It
does not provide executable memory allocation or dynamic trampolines.

The generated fficonfig.h, ffi.h and ffitarget.h come from the
x86_64-pc-linux-gnu build directory after running
`./configure --disable-shared --disable-multi-os-directory --disable-docs`.
The sources and assembly are compiled for the freestanding browser in
`user/browser/foundation.mk`. No host library archive is linked.
