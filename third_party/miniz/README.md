# miniz streaming inflater

Pinned upstream release 3.1.2: https://github.com/richgel999/miniz/tree/3.1.2
The MIT license is retained in LICENSE and miniz_tinfl.c.

Upstream SHA-256 values:

- miniz_tinfl.c: 2296ebd21ef9af5ebbefd5b454d4bb67d8fb4af2d24945e7fb32114374f75a76
- miniz_tinfl.h: da4850920fdf09f8877d9affabe1ebba1852ce4b1ebbd121f2ba7a7ea8e57e5d
- miniz_common.h: f1ba29821c8caef83585b328196aa346c5da7c82890a70a3d10d77c6cec0ed39
- LICENSE: 0115478d567121238cf6cc1c0c361926cf07a49d9e4c9e66da97fac6a01646b3

Local changes: miniz_tinfl.c includes wyzar_tinfl.h to build only the low-level
inflater. miniz_common.h supplies freestanding string declarations and disables
assert calls only in freestanding builds. miniz_export.h is an empty export macro.
No allocation, file I/O, zlib wrapper or archive APIs are used. Unaligned typed
loads are disabled. The app owns the inflater state and 32 KiB history ring.
