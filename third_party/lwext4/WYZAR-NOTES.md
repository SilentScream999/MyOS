# lwext4 integration

Upstream: https://github.com/gkostka/lwext4

Pinned revision: `58bcf89a121b72d4fb66334f1693d3b30e4cb9c5`.
Downloaded 2026-11-10. Local modifications are listed below.

This is a source snapshot, not a Git submodule. The kernel builds the library's
filesystem/journal sources and formatter, excluding its partition builder.
Configuration is in `src/fs/ext4_config_flags.mk`; private libc and allocator
bindings live in `src/fs/ext4_libc*` and `src/kernel.cpp`.

Licenses vary by file. Keep the upstream LICENSE and all source notices.
In particular extents and xattrs include GPL-2.0-or-later code; this dependency
must not be represented as wholly BSD licensed. Binary redistribution needs
the corresponding license/source obligations addressed. The system image
includes `/share/lwext4-license.txt`.

The adapter flushes the underlying device after each completed library write
because the upstream block interface has no separate ordering/barrier callback.
Do not remove those flushes without implementing and testing equivalent ordering
for journal descriptor/data/commit/checkpoint writes.
Unpublished first-boot targets are populated without a live journal and defer
device flushes until format/final close, before partition publication. Normal
mounted root ordering remains unchanged.

Local changes: `ext4_fexchange` exchanges two regular-file references in one
journal transaction for atomic destination publication. It leaves link counts
unchanged; the adapter removes the old temporary contents afterward. Directory
checksums and transaction commit errors are propagated. `ext4_frename` now also
returns journal commit errors rather than ignoring them. The upstream snapshot
is therefore locally modified; retain these notes with its original notices.

Formatter fixes in `ext4_mkfs.c`: compute free blocks from the actual final
group length rather than a full group; correct duplicated first-data-block
offset; update total inode count if a tiny final group is discarded. Geometry
is checked with e2fsck, including multi-block group descriptors at 32 GiB.

Timestamp integration: `ext4_set_timestamp_source` registers an optional UTC
seconds source. Creation, write (including same-size overwrite), truncate,
link/unlink/rename and exchange stamp already loaded inode references inside
their existing transactions. Rename leaves member mtime/birth unchanged and
updates both parents; ctime is metadata change, never exposed as creation time.
`ext4_inode_times_get/set` read/restore actual birth/mtime fields with signed
seconds and two epoch bits, checking optional field bounds against inode and
extra sizes. New stamps have one-second precision; no read-time atime updates.
The setter is used to restore dates on unpublished first-boot targets. The
kernel source is `src/fs/file_time.h`; host image installation uses `time(NULL)`.
An unset/failed clock does not invent a date or overwrite a known timestamp.
