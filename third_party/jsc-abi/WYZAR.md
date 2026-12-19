# C++ support for the JavaScriptCore guest runtime

Source from [GCC 11.4.0 libstdc++-v3](https://github.com/gcc-mirror/gcc/tree/releases/gcc-11.4.0/libstdc%2B%2B-v3).
The type information files and dyncast.cc come from libsupc++.
tree.cc comes from src/c++98. The hash table files in cxx11 and shared
come from src/c++11 and src/shared respectively.

The [build script](../../tools/build_jsc_guest.py) compiles these sources
with the target's emulated TLS and without Linux stack canaries. They
provide tree, hash policy and ICU runtime type support. The guest link
also uses the compiler's libgcc archive for arithmetic helpers.

See [GPLv3](COPYING3), the [GCC Runtime Library Exception](COPYING.RUNTIME)
and the individual file notices.
