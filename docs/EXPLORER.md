# File Explorer

Open **View** in the toolbar for **Extra large icons**, **Large icons**,
**Medium icons**, **Small icons**, or **Details**. Alt+V opens the menu; arrow
keys and Enter select a view, and Escape dismisses it. Ctrl+mouse wheel changes
icon size. Ctrl+Shift+1 selects Details; Ctrl+Shift+2 restores the remembered
icon size. The view and size are saved alongside sorting and Hidden preferences,
and older settings files still load. Arrow keys move through grid columns/rows; selection,
marquee, drag-and-drop and paging share the displayed item geometry.

Files have distinct default artwork for audio, video, images, archives, documents,
source code, applications and unknown types. The same artwork appears in file
pickers and File Search. Classification ignores extension case and does not
imply that a viewer or decoder supports every recognized format. These are
file-type icons; content thumbnails remain future work.

Back, Forward, Up and Refresh share the file picker's bordered icon-button
renderer. Refresh uses the Start menu's restart symbol; disabled navigation is
dimmed, hover shows its label, and the compact row leaves more room for the path.

PNG/JPG/JPEG files open in the native [Image Viewer](IMAGE_VIEWER.md) on
double-click, unless you choose another default for that extension. Open with
offers Notepad, Image Viewer, Music Player, Archive Manager and a custom app
picker; Enter opens the selected app, and I selects Image Viewer explicitly.
These files use a landscape picture icon and an Image type label in Explorer
and the shared file picker; extensions are recognized without regard to case.
For a single image, **Set as wallpaper...** opens the
[Wallpaper settings](DESKTOP_TOOLS.md) preview; Apply saves and changes it.

File Explorer is a native userspace `.wiz` app, available from Start or with:

```text
run /bin/explorer.wiz
```

It ships in the normal initrd and ext4 system image. Updating an existing image
adds it without requiring `FRESH=1`. Its build output is
`build/packages/explorer.wiz`; source is `user/explorer.cpp`.

ZIP files open in [Archive Manager](ARCHIVE_MANAGER.md) on double-click.
[File Search](FILE_SEARCH.md) can open results or their containing folders in
Explorer through the document-path interface.

## Browsing

- Home, Applications, App samples, Installed apps, System and Devices are in the sidebar.
- Double-click a folder or select it and press Enter to open it.
- Use Back, Forward, Up and Refresh; Backspace goes to the parent folder.
- Click the address bar, or press Ctrl+L, then enter an absolute or relative path.
- Up/Down selects rows; wheel-up scrolls toward earlier rows and wheel-down
  toward later rows. Hidden toggles dotfiles.
- Ctrl-click toggles individual items. Shift-click or Shift+Up/Down extends a
  range; Ctrl+Shift adds a range to the current selection. Ctrl+A selects all
  items in the folder/search; Ctrl+Shift+A selects the current page. Escape clears the selection. Right-clicking a selected row
  preserves the group for Copy, Cut, Copy as path and Delete.
- Folders stay before files. Click Name, Type (filename extension) or Size to sort; click again to
  reverse direction. Modified is a fourth column at widths of at least 1,000
  pixels, with Sort by date also available in More. Unknown timestamps display
  Unknown. Ext4 and RAMFS now track file/folder dates; old missing dates and
  special streams can remain unknown. Refresh reloads the listing metadata;
  Properties reads current metadata. See [timestamp semantics](EXT4.md). Sorting
  preserves selected items across pages. Sort column/direction and hidden-file
  visibility are saved for new Explorer windows; Refresh reloads saved settings.
  Changing sort
  starts a fresh scan, keeping a selected item visible when possible.
- Properties is in More and the item context menu, or press Alt+Enter. It shows
  the full path, type, exact file bytes, modification time and filesystem/free
  space where available. Folder and multi-selection Properties recursively count logical file bytes,
  files and descendant subfolders, including hidden entries and entries beyond
  the current browser page. Selected ancestors absorb selected descendants
  so overlapping selections are counted once. The selected root folders are
  excluded from the subfolder count. Without a selection, the current ordinary folder
  is counted; Trash requires selecting an item. Stop counting keeps partial totals; closing the dialog cancels.
  Properties uses the shared information-panel style and aligned label/value
  rows. Its height fits the summary, capped to the window. Long paths wrap;
  overflowing content scrolls with the wheel, arrows, Page Up/Down or Home/End.
  Close and Stop counting remain outside the scrolling content.
- Counting runs in batches of at most 32 traversal steps per update. It makes no
  filesystem changes. Unreadable/missing items, unsupported nodes, 255-byte path
  limits or 128-level traversal bounds produce explicit partial totals. Storage
  mount changes stop counting; byte overflow is also reported. This is a live
  traversal, not a snapshot; concurrent edits can affect totals. Volume space
  describes the inspected file or current folder, not an aggregate across drives.

## Toolbar overflow

The action toolbar stays on one row. Its primary actions remain visible when
they fit; secondary actions and any overflow move into the three-dot menu at the
right. Menu rows retain their action icons. New file, Hidden, Properties and Sort by
date are available there; Install/Pin appear for app packages and Extract all
appears for ZIP files. Eject is reserved outside the menu when browsing external
storage or Devices. It remains dimmed in Devices until a drive is selected.
Common temporarily unavailable commands remain dimmed; actions that do not
apply to the view/file type are omitted from the toolbar and overflow menu. Alt+M opens
the menu; arrows/Enter select an action and Escape dismisses it. Unavailable
actions are dimmed. Resizing recomputes which actions fit without adding rows.

## Open and extract ZIPs

Double-click/Open browses a ZIP in Archive Manager. Extract all is a separate
ZIP-only toolbar/context action. It opens a compact 540 by 280 extraction dialog
with a destination field and Open folder when finished checkbox. Extraction starts
only after choosing Extract; success closes the dialog and optionally opens the
new folder. See [Archive Manager](ARCHIVE_MANAGER.md) for limits and cleanup.

## Large folders and paged listings

Ordinary folders, Trash and Explorer search use globally sorted pages of up to
512 rows. This is a page size, not a directory/result limit. Previous/Next or
Ctrl+Page Up/Down reaches the other entries. Name, Type, Size and Modified sorting
apply to the whole source, with folders first and deterministic filename ties.

Loading examines up to 32 source entries/search steps per update and retains the
last complete page until the next one is ready. Stop or Escape cancels loading;
navigation starts a new scan. Long runs of hidden entries do not exhaust an
8,192-entry scan cap. Storage-generation changes, read failures and a detected
folder modification stop publication and leave the last page available with a
Refresh message. Listings are live traversals, not filesystem snapshots.

Ctrl-click selections carry across pages. Copy/cut, Copy as path, ZIP creation,
deletion/Trash/Restore and Properties use the selected paths, including those on
other pages. A plain click replaces the selection; select the current
page with Ctrl+Shift+A; Ctrl+A (or More > Select all) scans and selects the whole
folder, Trash or search result. The scan is cancellable and commits only when
complete; cancellation, storage changes or insufficient workspace preserve the
previous selection. Selection preparation for large clipboard, ZIP, Properties
and batch operations also runs in steps of up to 32 roots, with cancellation
before filesystem changes. Selection size is limited by the shared workspace,
rather than a 512-item cap. ZIP creation separately retains its 4,096-entry limit
(including descendants); Copy as path retains the 64 KiB text clipboard limit.
Navigating to another folder or
starting/clearing a search resets the selection. Opening a containing folder or
a launched document selects its item even when it lies beyond the first page.

Memory stays bounded: one displayed page, one candidate heap and a shared
24 MiB slab workspace for selected records, clipboard paths, ZIP sources and
operation plans. ABI 25 backs and recycles slabs as lists grow, using explicit
private allocation instead of reserving 24 MiB in launch BSS. Selecting all temporarily keeps both
the old and new selection so a failed/cancelled scan can roll back. The maximum
selection therefore depends on other live workspace users. A full workspace
reports an error before preparing an incomplete filesystem operation. Each page rescans the
source to maintain global order
without retaining every entry; loading a very large folder can therefore take
time. The UI can process input and cancel between scan steps. Transfer traversal
and whole-folder Properties remain independent of the displayed page.

## Drag selection and folder favourites

Drag in the row area to the right of the Name column, or below the
entries to draw a selection rectangle. Plain dragging replaces
selection, Ctrl-drag toggles the covered rows, and Shift-drag adds covered rows.
Dragging near the top/bottom scrolls the current page; use paging or Select all
for other pages. Releasing outside the window ends the drag. Escape or a resize
ends the gesture, retaining the current selection. Dragging an icon/name instead
transfers the selected file(s) or folder(s).

Copy/Cut in one Explorer and Paste in another uses a shared typed file clipboard.
The clipboard survives closing its source Explorer. A paste holds its own
snapshot of paths and copy/move intent; copying a new selection elsewhere does
not change an existing transfer. File contents are read and validated by the
transfer engine when the operation runs.
Cut snapshots allow only one active paste, and remove roots from that snapshot
only after a successful move. Cancelled, failed or skipped roots stay available.
Copy as path remains a separate text clipboard action. Large publication/import
steps yield every 32 paths; cancellation leaves filesystem contents unchanged
until the existing transfer engine starts.

Drag selected names/icons to another Explorer's file list to use its current
folder, or onto a folder row to use that folder. Home/other Places, mounted drives
and favourites are also drop targets; unavailable pinned folders are rejected.
A destination outline, sidebar highlight, status line and a pointer-following
file-stack preview show the item count and Copy/Move/No drop state. The default is move within the same mounted
volume and copy between volumes; Ctrl forces copy and Shift forces move (Ctrl
wins if both are held). Explorer uses the same progress, conflict, Retry/Skip,
safe publication and cancellation paths as Paste. Dropping into a folder opens
that folder in the receiver. Drops onto toolbars, Trash, search results or busy
windows are rejected. Escape, closing the source during a drag, or releasing
outside a valid Explorer target cancels the drag. File drags keep the existing
clipboard unchanged. Holding over a valid folder/sidebar target for 800 ms opens
it without releasing the drag. The destination file list and sidebar scroll
near their edges, within the current page. Hover timers reset when the target or
scroll position changes. Taskbar/window activation while dragging and automatic
page changes remain future work.

All open Explorers observe completed-operation notifications and refresh when
idle, including an open search. This is best-effort UI refresh, not a filesystem
namespace snapshot.

More > Pin selected folder pins the one selected folder; otherwise Pin current
folder pins the open folder. The same action becomes Unpin folder for a pinned
target. Favourites appear in the sidebar and persist in the versioned
`/home/.explorer-favourites` configuration, saved with atomic replacement. Up to
32 absolute folder paths are retained. Missing drives/folders remain pinned and
appear dimmed; clicking them reports that they are unavailable. Right-click a
favourite to open or unpin it. Scroll over the sidebar to reach all favourites
and devices; Trash stays at the bottom. Refresh/navigation rereads preferences
from other Explorer windows. Malformed configurations are not partially loaded.

Sort headers use a drawn chevron beside the active column title. Properties and
Sort by date have dedicated vector icons; New file/folder plus signs are centered
inside their outlines. The More menu retains action icons and scrolls when its
contents exceed the available height; arrow keys also reveal the current action.
Eject continues to have a reserved inline toolbar position.

## Search in Explorer

The search bar sits beside the address bar. Click it or press Ctrl+F, enter part
of a name and press Enter. Results appear in the same Explorer window and cover
the current folder and its descendants, including hidden items. Matching ignores
ASCII case. Rows show the filename and containing folder; opening/copying a result
uses its full path. Right-click > Open folder location returns to that folder
and selects the item.

Search scans up to 32 entries per update. Escape cancels an active page scan and
keeps the last complete page; Escape again, the search bar's x control or an empty
search returns to the normal folder list. Refresh reruns the active query.
Results are paged without a 512-result total cap. Paths and nesting remain bounded
to 255 bytes and 128 levels, with skipped work reported. Renaming, deleting, moving and pasting require opening the containing
folder first. Copy, Copy as path and Compress to ZIP work on selected results.
The standalone [File Search](FILE_SEARCH.md) app remains available with its own
1,024-result limit.

## Create ZIP archives

Select one file, several files, a folder or a mixture of files and folders. Use
the zipper toolbar button (hover label: Compress to ZIP), right-click > Compress
to ZIP, or Ctrl+Shift+Z. Enter a new ZIP filename and choose Create ZIP. The output
is placed in the folder being browsed; an existing destination is refused. Sources
are kept. Folder contents include hidden files and empty directories. A selected
folder and its selected descendants are archived once. Paths are relative to the
folder being browsed, including for search results.

Creation scans the selection before writing, then streams compression in 32 KiB
blocks with progress and Cancel/Escape. It writes a private temporary, flushes it
and renames it to the chosen filename only after completing and validating the
archive. A changed source, write/flush error or cancellation removes the unfinished
temporary when storage is reachable and leaves any existing destination intact.
The completed ZIP is selected in Explorer. Closing Explorer cancels active ZIP work.

The writer supports up to 4,096 file/folder entries and printable ASCII paths up
to 255 bytes. It automatically uses ZIP64 for large member sizes or archive
offsets, with 64-bit streaming counters bounded by the VFS signed seek range.
Filesystem capacity and per-file limits still apply; FAT32 files cannot exceed
4 GiB minus one byte. It uses Deflate with fixed Huffman coding and LZ77 matches;
incompressible blocks are stored. ZIP64 headers reserve room for worst-case
compressed size before streaming starts. Sources too close to the seek ceiling
for Deflate overhead use ZIP's stored method. Known modification times are stored in
ZIP's DOS timestamp format; unavailable times use January 1, 1980. ZIP creation
is a live traversal with per-file identity/revision checks, not a filesystem-wide
snapshot. See [Archive Manager](ARCHIVE_MANAGER.md) for reading/extraction limits.

## Files and apps

- Double-click `.wiz` and `.elf` programs to launch them. Explorer remains usable
  while they run. GUI apps are independent; console apps get a private terminal
  window. Closing Explorer leaves launched programs running. Double-click runs
  a package; select it and use Install to install it.
- Select a `.wiz` and choose Install or Pin to use the same verified package
  manager as the shell. Downgrades remain refused. Reopen Start to refresh it.
- Common text extensions open in [Notepad](NOTEPAD.md) for editing. Right-click
  a file for Open, Open with..., Copy, Cut, Rename and Delete. Open with uses the
  shared content-sized dialog style, with app icons, selectable rows and a compact
  scrollable layout at the minimum window size. Arrow keys choose an app; Enter
  opens it; Tab reaches the default checkbox, app picker, Open and Cancel.
  Double-clicking a row also opens it. N/I/M/A select the built-in text/image/
  music/archive apps. Choose app opens the common file picker for a .wiz/.elf.
  Always use for .ext saves a per-extension default; Reset (or R) restores the
  system behavior. Files without an extension can be opened once, but do not
  get a default association. Executable .wiz/.elf files retain normal launching.
- Copy as path copies the selected files or folders' full absolute paths as text
  to the shared clipboard. Ctrl+Shift+C does the same. Paths are unquoted,
  including spaces, and can be pasted into Notepad, file dialogs or Explorer's
  address field with Ctrl+V for a single path. Multiple paths are separated by
  newlines. This does not replace Explorer's file-copy selection.
- Other files open a read-only text preview of up to 4 KiB. Binary files show a
  message that no viewer is installed for their type. PNG/JPEG files already
  open in Image Viewer; inline Explorer thumbnails/preview panes remain
  separate follow-ups.
- New folder, New file and Rename use a name dialog. Enter confirms; Escape cancels.
- Copy/Cut and Paste process all selected items across folders. File copies are
  staged under an exclusive hidden temporary name and synchronized before publication.
  A failed copy keeps the source. Rename and app-specific actions use one item.
- An existing destination opens a conflict dialog: Replace, Rename or Cancel.
  Replace swaps in the complete staged file, preserving the existing file until
  publication. Staged replacements commit in the kernel: ext4/RAMFS use atomic
  exchange; FAT32/exFAT use a durable save record and cold-mount recovery. An
  interrupted replacement restores a complete old or new file to its expected
  name. Rename keeps both files, using names such as
  `report (1).txt`, `report (2).txt`, and so on. Replacing a folder with a file
  or vice versa is refused; Rename can keep both. Matching folders merge and
  use this dialog for conflicting files inside them. The destination path is
  shown so nested conflicts can be identified.
  The checkbox applies Replace or Rename to all remaining conflicts in that
  paste only. Cancel stops the remaining batch and keeps completed items.
  R chooses Replace, N chooses Rename, Space toggles the checkbox, Tab moves
  between actions, Enter confirms the highlighted action and Escape cancels.
- Copy, Move and Delete first count the entire selection, including nested
  files and folders. Counting is cancellable and makes no filesystem changes;
  unreadable folders and unsupported paths stop the operation before it starts.
- The popup shows one overall progress bar for the entire operation, completed
  bytes / total bytes in a shared unit (for example `12.3 / 48.0 MB`), and
  completed / total file and folder counts. It also shows the current file;
  the totals and progress bar do not reset between files. Zero-byte trees use
  item counts for progress. A same-filesystem folder move by rename credits
  every descendant at once. Counts reflect the initial scan and may adjust if
  source contents change during the operation.
- Copies and moves show average speed and estimated remaining time for the
  whole operation after counting. Escape or Cancel stops an active operation.
  Closing Explorer also cancels and removes its staged file when storage is reachable.
  Successful transfers close the popup automatically. Errors stay visible.
- Paste errors during initial source/destination checks or file creation also
  open the transfer popup, including failures before copying begins.
- Folder Copy/Paste includes all descendants, hidden files and empty folders.
  Traversal streams directory entries independently of the browser page.
  Dotted folder names receive the suffix after the whole name, such as
  `photos.backup (1)`. Copying or moving a folder into itself or a descendant is
  rejected before any selected root is changed. Paths must fit the existing
  256-byte path buffers; traversal is bounded to 128 folder levels.
- Cut/Paste moves files and folders within the same filesystem by rename when
  possible. Across filesystems, or when merging folders, each source file is
  removed only after its destination is synchronized and published. Source
  folders are removed only when empty. A directory read, write, publication or
  source-removal error stops the remaining batch.
- Tree transfers commit one item at a time. Cancellation keeps completed work
  and may leave partially filled destination folders; already moved files stay
  at the destination. It does not roll back the entire tree. Avoid modifying
  source files during transfer: kernel file identity and mutation versions detect
  same-size edits even when timestamps are unavailable. Cross-volume moves keep
  the source descriptor until an atomic validate/close/unlink step; a changed or
  replaced source is retained. This is not a whole-tree snapshot or protection against
  every concurrent edit or power failure. Only regular files and folders are
  supported; device nodes are refused.
- Copying the read-only live boot log exports the prefix captured when copying
  starts, even if more output arrives during the operation. This works for
  `/bootlog.txt` and `/run/boot.log`. Live logs can be copied, not moved.
- Devices opens `/mnt`. External FAT32 and exFAT volumes use their volume labels,
  with capacity-based names for unlabeled drives. Connected drives also appear
  in the sidebar. Arrival/removal refreshes automatically, preserving selection
  where possible. Refresh is deferred while a dialog or address edit is active.
- The Devices disclosure arrow shows or hides its drive rows. Clicking the
  Devices label opens the drive list. Expansion state is kept for that Explorer
  window while drives arrive and leave. External volumes use a thumb-drive icon.
  Oversized FAT32 files and insufficient free space are rejected before copying.
- Select an external drive in Devices, or browse inside it, and choose Eject.
  Busy drives are refused. Successful eject returns to Devices with a status
  message, including a warning when the device cannot explicitly flush its cache.
- Delete (also the Delete key) asks to move the whole selection to Trash.
  Files and entire folder trees are moved by rename, preserving their contents
  and metadata. Open Trash at the bottom of the sidebar (or enter `trash:` in
  the address bar). The view aggregates the system volume and connected external
  volumes. Selecting an item shows its original path in the status bar.
- Restore, or double-click/Enter on a Trash item, returns it to its original
  location. Missing parents are recreated. Existing files and folders are never
  overwritten: duplicates receive numbered names such as `report (1).txt` or
  `photos.backup (1)`. Restore follows a removable volume if its mount label has
  changed. Unavailable locations leave their items in Trash.
- Trash continues to use space on the original volume. A private `.wyzar-trash`
  store on that volume contains an exclusively reserved box per item, with an
  original-location record flushed before moving the payload. Records persist
  across Explorer sessions. This is MyOS's own format, not a Linux desktop Trash
  format. If Trash cannot be created, its metadata cannot be written/flushed,
  or a same-volume rename is unavailable, the original is kept; Delete never
  falls back to permanent deletion. Kernel mount discovery locates the owning
  filesystem, including mounts such as `/tmp` outside `/mnt`; Trash never guesses
  a volume from its directory name.
- Ejecting a drive keeps its Trash on that drive. Disconnected items disappear
  from the view until reconnection. Empty Trash only affects currently connected
  stores and includes items beyond the displayed page. It requires a
  separate permanent-deletion confirmation. Corrupt origin records keep their
  payloads visible as recovered items; automatic Restore is refused.
- Shift+Delete outside Trash, or Delete inside Trash, asks for permanent deletion.
  It recursively removes hidden files and subfolders, removing each folder only
  when empty. The progress popup remains cancellable between items. An error
  stops the remaining operation; already permanently deleted items cannot be
  restored. A directory-read error during counting leaves every selected item
  intact. Device roots, `/mnt`, system roots such as `/dev`, and direct mutation
  of Trash storage are refused; external drive roots use Eject instead. Trash
  and Restore do not replace the file-copy clipboard.
- Failed items offer Retry, Skip, Skip All and Cancel (R, S, A, Escape). Retry
  repeats the failed item; Skip keeps its remaining source contents and continues
  later siblings. Partial source folders are retained during moves/deletion.
  During counting, Skip omits the current selected root and continues counting
  the rest. Skip All applies only to errors in this operation, independently of
  the name-conflict checkbox. Completion reports skipped items. Storage mount
  changes stop the operation: verify the drives and start again rather than
  accidentally continuing against replacement media.

Ctrl+C/Ctrl+X/Ctrl+V copy, cut and paste in Explorer. Ctrl+C in a private console
interrupts that console's program, and Ctrl+C in the main Terminal affects only
its foreground console program. Neither cancels an unrelated Explorer window.

The first version uses the built-in Selawik atlas and printable ASCII. Names
are stored intact, but unsupported glyphs render as `?`. Listings use bounded
512-row pages with access to subsequent entries. The window starts at 860 by 560
pixels and can be resized from any edge or corner, down to 600 by 360 pixels.
Text and icons keep their size, toolbar actions overflow into More, and larger windows show
more rows. Dialogs and the empty-folder message follow the new client bounds.
The shared title bar provides minimize, maximize/restore and close. Minimized
windows stay on the taskbar; click their taskbar button to restore them.
Double-click the title bar to maximize or restore without using its button.

## Implementation and verification

`user/native_ui.h` provides the small userspace syscall and surface drawing
helpers. Filesystem calls use the existing VFS ABI. Syscall 212 (`TRYWAIT`)
adds a nonblocking exact-child wait without changing the existing two-argument
`WAITPID` ABI. Package ABI 3 adds `LAUNCH` (213) and private console channels
(214). ABI 4 adds native window resizing (206–208 and event 8); Explorer requires
ABI 19 for file-drag feedback and the overlay preview (230), in addition to guarded file operations
(229), recoverable staged publication and mount discovery (221 actions 2/3). Older apps continue to work with the new kernel.
Existing ABI 1 through 18 apps remain supported. Icons are geometric PNGs generated by
`python3 tools/create_default_icons.py --only explorer`.

Explorer's file rows use small antialiased vector drawings: connected gold
folders, paper documents and purple wizard hats for `.wiz` packages. Rounded
toolbar buttons share the violet/gold palette, highlight on hover and dim actions
that do not apply to the selection. New file, Rename, Copy, Cut, Paste, Delete
and Hidden use icons with hover tooltips. New folder, Install, Pin and Eject keep
their text labels.

```sh
make test-explorer
make test-explorer-safety
make test-explorer-safety-qemu
make test-console test-resize
make iso PERSIST_DISK=.storage-test/explorer-seed.img ROOT_MIB=64
python3 tests/qemu_explorer_test.py
```

Host tests run the real Explorer operations and input handling against a sandbox
with ASan/UBSan, including Trash/Restore, duplicate names and restore collisions,
guarded same-size edits and source replacement, non-`/mnt` volume discovery,
Retry/Skip/Skip All and preservation of partially moved source folders,
missing parents, removable volumes/relabeling, failed metadata writes and flushes,
corrupt records, Empty Trash beyond 512 entries, multi-selection, recursive folder deletion,
monotonic overall byte progress, file/folder counts, cancellable counting,
protected drive roots, recursive folder copies and moves,
folder merging, hidden/empty folders, trees with over 512 children, self-copy
guards, nested failures, batch copies/moves/deletes,
replace-all/rename-all, cancellation, failed-copy cleanup, replacement rollback,
sorting, navigation, previews and launch bookkeeping. They also render a conflict
dialog to `.storage-test/explorer-host.ppm.conflict.ppm` and the main window to
`.storage-test/explorer-host.png`. The QEMU test boots a disposable seed copy,
checks the actual nonblocking wait syscall, launches Explorer from Start, uses
real mouse/keyboard input, resizes Explorer, consoles, all built-in windows and
a legacy GUI app, launches console and GUI apps, and validates saved
files with the Linux ext4 checker. Screenshots are in `.storage-test/`.

The focused `qemu_explorer_safety_test.py` boots a disposable seed copy, exercises
the real snapshot/consume/publication syscalls and GUI Trash/Restore (including
`/tmp`), recursive permanent deletion, overall cross-volume move progress and
Retry/Skip. It unplugs/reconnects a separate disposable FAT32 volume during a
copy, then cold-boots the guest and restores a persisted Trash item. It verifies
guest file contents and checks the extracted ext4 filesystem with `e2fsck`.


Shared file exchange is bounded to 32,768 paths per offer (256 bytes per path)
and 32 MiB of kernel heap across staging, clipboard, drag, and reader snapshots.
Explorer retains its separate 24 MiB workspace limit. Syscall 230 checks ownership
of the caller's window and the request span. Offers publish atomically; upload
failure keeps the old clipboard. Window teardown releases staging/read/drop
references, while a committed clipboard retains its own reference. Drop delivery
is one-shot and stored separately from the bounded mouse-event queue. A closing
receiver releases its claim; completed filesystem work stays committed.


## Saved views and default applications

`/home/.explorer-settings` is a versioned, atomically replaced configuration.
Its `view=column,descending,hidden` row stores a global starting view (columns:
0 Name, 1 Type, 2 Size, 3 Modified). Up to 32 extension/application associations
follow as `.extension<TAB>/absolute/application.wiz` or `.elf` lines. Extensions
are normalized to lowercase and limited to 31 bytes; application paths retain
case and the normal 255-byte limit. The complete file is bounded to 10,000 bytes.

New windows load the saved view, while existing windows retain their view until
Refresh or an explicit sort/Hidden change. Default app choices are reread before
opening files, so other windows observe them. View and association saves first
reread the configuration and merge their change, preserving the other fields.
Invalid, duplicated or truncated records do not partially apply and are not
overwritten by a save attempt. A failed save keeps the prior file; view changes
still apply to the current window. Defaults are saved only after a successful
launch; an unavailable saved app reports an error and can be changed/reset from
Open with. Choosing an app once leaves the existing association unchanged.

The drag badge is a pointer-free snapshot in the desktop overlay. Old and new
badge bounds participate in damage tracking, including stationary Copy/Move
changes and source closure. Cursor-only save/restore shortcuts are bypassed while
the badge is present; the master scene stays free of preview pixels. Physical
GPU validation remains separate from host/QEMU coverage.

## Replace crash investigation (2026-12-06)

The owner reported a kernel-stack overflow in `/bin/explorer.wiz` when replacing
an existing `audio-status.txt` on the ThinkPad's external exFAT drive. The photo
also shows repeated audio underruns; audio remains a separate unresolved issue.

The debug kernel's shared syscall dispatcher reserved 7,384 stack bytes on
every syscall, including file publication, before nested FAT/exFAT and USB work.
Bulky syscall locals now live in separate non-inlined handlers. With the normal
build flags, the dispatcher uses 648 bytes and the file-operation handler uses
616 bytes. User-task kernel stacks remain 16 KiB; stack-canary checks remain on.
`make test-syscall-stack` caps each of these two frames at 1,024 bytes.

QEMU regressions complete the GUI conflict dialog's Replace action and 32
subsequent staged replacements on each of exFAT and FAT32, with expected file
bytes and an intact Explorer kernel-stack guard. FAT32/exFAT host tests also
verify sector-write failure recovery. The owner subsequently confirmed the
requested Replace retest worked on the ThinkPad. Broader filesystem/device
coverage remains separate from this specific crash fix.
