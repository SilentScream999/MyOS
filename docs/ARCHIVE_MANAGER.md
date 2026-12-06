# Archive Manager and ZIP extraction

Archive Manager remains a native, resizable ZIP contents browser at
`/bin/archive_manager.wiz`. Open it from Start or double-click a `.zip` in Explorer.
Opening a ZIP lists its contents; it does not start extraction or open the
extraction dialog. Open ZIP / Ctrl+O uses the common file browser. Ctrl+L focuses
the thin-bordered archive-path field. The contents list browses one archive
folder at a time, synthesizing folders
when only their descendants have ZIP records. Double-click/Enter opens a folder;
Up, Backspace or Escape returns to its parent. Folders sort first. Wheel/arrow
navigation scrolls/selects. Double-click/Enter on a supported file opens a verified
temporary copy in its document app; see member opening below.

Ctrl-click toggles selections, Shift-click/Shift+arrows selects a range, and
Ctrl+A selects the current folder's listed items. Extract selected opens a compact
540 by 280 confirmation window owned by Archive Manager. It uses the same
streaming extractor and open-folder option as Extract all. Selected folders
include every descendant, including empty folders, while preserving paths from
the archive root. Unselected members are skipped, and progress counts selected
bytes only. Cancelling/closing this dialog keeps Archive Manager open. Closing
the browser cancels its selected extraction.

## Details and archive testing

The `...` menu holds Details (Alt+Enter) and Test archive (Ctrl+T), keeping the
toolbar on one row. Details summarizes the selected items and their descendants;
with no selection it summarizes the whole archive. It shows file and explicit
folder-record counts, packed/unpacked bytes and packed size as a percentage of
original size. Packed bytes count member data, excluding ZIP record overhead.
Synthesized folders do not add folder records. One selected member also shows
its Stored/Deflate method and DOS modification date, labeled ZIP local time;
invalid or missing dates display Unknown. Multiple members have no single date.

Details and Test archive share Explorer Properties' panel style and label/value
layout. Height follows the wrapped content, capped to the parent window. Long
paths and messages wrap; the wheel, arrows, Page Up/Down and Home/End scroll
overflow while the Close/Cancel button stays outside the content. A completed
test omits the current-member row and fits the shorter result. The compact
extraction form uses the same colours, buttons and progress bar.

Test archive verifies the entire indexed archive, regardless of selection. It
streams every member, including empty/directory streams, through the same
decoder, exact-size and CRC checks as extraction, then discards the output.
It creates no files, folders, temporary copies or preferences and opens no viewer.
The panel shows the current member, completed-entry count and checked bytes.
Cancel or Escape stops between bounded work steps and keeps a cancelled result;
Close or Escape then returns to the browser. Errors retain the failing member's
name and a reason. Source identity/revision checks stop a test if the archive
changes or storage becomes unavailable. A passed test verifies data integrity,
not authenticity or the safety of executing archived programs.

## Compact extraction

Choose Extract all in Explorer's toolbar/context menu or in Archive Manager.
This launches the internal `/share/system/extract.wiz` helper, a 540 by 280 client
area with a destination field, progress, Extract/Cancel and an **Open folder when
finished** checkbox. The helper shares the same reader/extractor as the standalone
browser and is installed outside Start discovery.

The initial destination is the last valid extraction parent, falling back to
the ZIP's containing folder. Browse opens the shared folder-only picker; choose
the current folder or a selected subfolder, or use Ctrl+Enter. Enter navigates
folders. The typed absolute parent field is also available. Cancelling Browse
keeps the previous destination and does not start extraction. The last valid
parent is saved in `/home/.archive.cfg` after Extract starts; a missing, invalid
or unavailable remembered folder falls back to the ZIP parent.

Choose Extract to begin. A new folder named after the ZIP is created,
with a numbered suffix if that name already exists. Extraction never merges into
an existing tree or deliberately replaces files. No file writes start before the
user chooses Extract.

The open-folder checkbox is checked initially. Successful extraction opens the
result in Explorer if selected, then closes the compact dialog. Unchecking it
keeps the folder from opening. Failure stays visible and never opens the folder.
Cancel, Escape or closing the dialog stops between bounded work steps. Completed
entries and created folders remain; the unfinished private file is closed and
removed when storage is reachable. Cancellation is not whole-tree rollback.
Cleanup can fail after a drive is disconnected.

## Open individual members

A file double-click/Enter extracts only that member to a fresh private directory
under `/tmp/.wyzar-archive-PID-N/`, preserving its archive path. The same streaming
CRC/size/source checks apply; the document app launches only after publication of
a verified copy. Supported handlers are Notepad for common text/source extensions,
Image Viewer for PNG/JPEG, Music Player for MP3 and Archive Manager for nested
ZIPs. Other types, including `.wiz`/executables, require explicit extraction;
double-clicking an archive member never launches a program from its contents.

Temporary copies are bounded per browser: 32 MiB per member, 64 MiB total member
bytes and 16 active/retained copies. Text must fit Notepad's current 64 KiB limit.
Larger files remain available through Extract selected. Escape/Cancel stops
copying before a viewer is launched.

Notepad labels an archive copy and routes Save/Save As to a persistent filename
(initially `/home/<member-name>`). Saving into the owned temporary path is refused.
Edits are exported; the ZIP is never rewritten implicitly.

While the owning Archive Manager remains open, it observes the detached viewer
in coherent process snapshots, then removes an unchanged temporary copy and its empty private
parents after the viewer exits. An incomplete process snapshot cannot prove a
viewer has exited, so cleanup waits for complete information. Identity/revision/size
checks protect changed copies. Changed or still
open copies are retained with a status message. Closing Archive Manager while a
viewer is open leaves that viewer's files available until reboot, when RAMFS
`/tmp` is discarded. Viewers do not depend on the original browser remaining open.

## Create ZIP archives

Explorer's Compress to ZIP accepts a single file, multiple files, folders or mixed
selections. It preserves relative paths, hidden entries and empty folders, and
streams Deflate compression with progress/cancellation. Sources stay in place,
existing outputs are refused, and a completed ZIP is published from a flushed
private temporary. Known modification times are retained in DOS timestamp format.
See [Explorer](EXPLORER.md#create-zip-archives).

The encoder follows [RFC 1951](https://www.rfc-editor.org/rfc/rfc1951). Python's
ZIP reader and zlib independently check generated archives/blocks; the native
reader also verifies created archives in QEMU.

## Supported ZIP subset and larger files

- Single-disk ZIP32 and ZIP64, stored (method 0) or Deflate (method 8), including
  data descriptors, empty files, nested folders and archive comments. ZIP64 local
  extra fields, central extra fields, end records and locators are supported,
  including small files written with ZIP64 metadata and signature-free descriptors.
- Creation automatically reserves ZIP64 headers when source size or worst-case
  compressed size requires them, and emits ZIP64 directory/end records for large
  sizes or offsets. Ordinary small archives remain ZIP32.
- Up to 4,096 entries, including directories. Member sizes, archive offsets and
  aggregate byte counters are 64-bit, bounded by the VFS signed 64-bit seek range.
  Actual files remain limited by filesystem capacity and implementation limits.
  FAT32 cannot hold a file larger than 4 GiB minus one byte; extraction rejects
  an oversized selected member before creating an output folder. Use ext4 or
  exFAT for larger members. Multi-disk archives remain unsupported.
- Printable ASCII paths up to 255 bytes. Absolute paths, backslashes, drive
  prefixes, empty/dot/parent components, embedded nulls and component names ending
  in a space or dot are rejected. The last rule prevents FAT path aliases.
- Encrypted members, symlinks, devices, other Unix special files and non-ASCII
  names are refused explicitly.

These are application limits, not general ZIP compatibility. Both
creation and extraction stream data instead of allocating whole members. A 32 KiB
input buffer, 32 KiB output/history ring and bounded inflater state replace the
old 8/16 MiB scratch arenas. This supports large files without increasing memory
in proportion to their size; actual completion also depends on destination space.

Record interpretation follows the [PKWARE ZIP specification](https://pkware.cachefly.net/webdocs/casestudies/APPNOTE.TXT).
Extraction uses miniz 3.1.2's low-level coroutine, with no allocation, stdio or
library archive API. The pinned source, hashes, local integration changes and MIT
license are in `third_party/miniz/`. Installed images include
`/share/miniz-license.txt`.

## Validation and publication

Indexing validates end/central/local records, ranges, names, flags and sizes. It
rejects duplicate paths and file/folder conflicts before extraction starts. Final
selected path lengths are checked before creating the root folder.

Each member streams into an exclusive private temporary while its CRC32 and exact
unpacked size are checked. Only after successful completion/checksum, source
revalidation and flush is the closed temporary renamed to its final path. An
occupied destination, changed archive, corrupt/truncated stream or I/O failure
stops extraction and cleans up the unfinished temporary when possible. Previously
completed files remain. This is not a whole-archive atomic transaction.

Reads, decoding, checksum updates and output writes have bounded work steps, so
cancellation can be handled throughout a large member. A ring buffer preserves
Deflate back-references without retaining all output. CRC/size failures cannot
publish the damaged member. Per-file identity/revision checks guard creation and
extraction; neither operation is a filesystem-wide snapshot.

## Build and verification

```sh
make test-desktop-tools test-explorer test-zip64
python3 tests/ext4_image_test.py
make iso
python3 tests/qemu_desktop_tools_test.py
python3 tests/qemu_bundled_apps_test.py
```

Host sanitizer tests include 20 MiB stored and 32 MiB Deflate extraction, 16 MiB
creation, ring wrapping, partial I/O, malformed streams/records, CRC failures,
mutation, cancellation, occupied outputs and path/entry/size bounds. UI tests cover
one-pixel field outlines, the compact dialog and both checkbox settings, folder-only picking, remembered destinations, safe
member dispatch, cancellation, CRC rejection, viewer lifetime and retained copies. Explorer
tests check overflow access and separate browse/extract actions. ZIP64 fixtures
from Python cover local-only/full metadata, signed/unsigned descriptors, a CRC
equal to the descriptor signature, empty archives and malformed sizes/offsets,
extras, versions, disk fields and entry counts. The native writer is independently
verified with Python's ZIP reader.

`make test-zip64` additionally streams a real sparse source larger than 4 GiB
through native stored/Deflate creation, extraction and CRC validation, then checks it independently
with Python. Sparse archives exercise actual local-header and central-directory
offsets beyond 4 GiB from both writers. Sparse zero writes avoid allocating several
gigabytes on the host; production decoding and checksums still process every byte.

The diskless guest exercises a ZIP64 archive with a 20 MiB member, compact confirmation/automatic folder
opening, browse-on-double-click, explicit extraction, toolbar overflow, search,
Notepad and ZIP creation. Persistent-image checks compare all packages and the
internal extraction helper against their build outputs. Physical USB failure and
performance behavior and multi-gigabyte guest workloads still require hardware testing.
