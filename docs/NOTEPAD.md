# Notepad

Notepad is a native, resizable GUI package available in Start or through
`run /bin/notepad.wiz`. The normal initrd and persistent system-image update
include it; no fresh image is needed. Its source is `user/notepad.cpp`.

The menu bar provides File, Edit, View and Help dropdowns. File contains New,
Open, Save, Save As and Exit; Edit contains Undo, Redo, Cut, Copy, Paste, Delete and
Select All, Find, Find Next, Replace and Go to Line. Unavailable editing actions
are dimmed. View toggles the status bar and logical line numbers;
Help shows About. Click a menu or use Alt+F/E/V/H, arrows, Enter and Escape.
Ctrl+N, Ctrl+O, Ctrl+S and Ctrl+Shift+S remain available.
The filename and unsaved indicator share the menu row. The status bar shows
messages and the caret's logical line/column. The document starts directly below
the menus. Line numbers are off initially; View > Line Numbers enables them.

Open, first save and Save As use the shared Explorer-style file browser.
Ctrl+S saves an existing writable document directly. Use the Home,
Applications, System and Devices sidebar, double-click folders or select one
and press Enter, and select files from the list. Up and Alt+Up navigate to the
parent folder; Ctrl+L edits the folder address. Paste a full file path there and
press Enter to reveal and select that file, then choose Open or Save. The mouse wheel scrolls the list.
Click File name to type a new save name, including spaces. All files and Text
files filters control the listing, and Tab moves between filename, list and
address fields. Lists are bounded to 512 visible entries and report truncation.
Cancel or closing the browser leaves the document intact.
The file browser asks before replacing an existing file. New, Open and closing the
window ask to Save, Discard or Cancel if there are unsaved edits. A failed
read retains the current document; a failed save retains edits in memory.
Saves use VFS replacement. ext4 uses atomic replacement. External FAT32/exFAT
saves stage the new content and keep a backup during publication, with recovery
on subsequent lookup if a save is interrupted.

Click to place the caret. Arrow keys move it; Shift+arrows and Shift+click
select text. Ctrl+A selects all. Ctrl+C/X/V use the shared desktop text clipboard,
including paths copied in Explorer. Ctrl+Z undoes an edit; Ctrl+Y or Ctrl+Shift+Z
redoes it. The mouse wheel scrolls lines;
long lines wrap without modifying file bytes, and moving the caret scrolls to
keep it visible. Page Up/Down move by a viewport of visual rows.
Home/End move to line boundaries, Ctrl+Home/End to document boundaries, and
Delete removes the selection or next character.

This version supports ASCII text up to 64 KiB. Binary, non-ASCII and oversized
files are refused without changing them. Existing CR, LF and tab bytes survive
opening and saving. Tabs use four-space tab stops; CR has no painted width.
New lines use LF. Unicode and larger documents remain future work.

## Undo and redo

History retains up to 32 edit steps in a shared ring (about 2 MiB at maximum).
ABI 25 allocates snapshot text on use and grows layout storage geometrically;
an empty editor initially commits only 64 KiB for layout. Reusable capacities
remain until exit. See [Application memory](APP_MEMORY.md).
Continuous typing, backspacing or forward deletion groups into a step until a
short pause, caret/selection movement or another command. Newlines, tabs, paste,
cut, selection replacements and Replace all are separate steps. Undo and redo
restore text and caret/selection; layout is reflowed for the current window size.
The oldest steps are discarded when the history budget is full.

A new edit after undo discards redo. Rejected edits and replacements that change
no bytes preserve history. Saving keeps history and marks the current version as
saved: undoing away from it marks the document unsaved, and returning through
undo/redo clears that marker. A failed save preserves the previous saved version.
Successful Open and New clear history; a failed Open leaves it intact. History
is held in memory for the current document and is not retained after closing.

## Editing archive copies

Archive Manager opens supported text members as verified temporary copies under
`/tmp/.wyzar-archive-PID-N/`. Notepad identifies these documents in its status
message. Save and Save As open the normal save dialog, initially proposing
`/home/<member-name>`. Direct saves into the owned archive-copy directory are
refused; an exported document then behaves as an ordinary file. Existing unsaved
prompts and atomic-save failure handling still apply. Editing a member does not
rewrite its ZIP. See [Archive Manager](ARCHIVE_MANAGER.md) for temporary lifetime
and cleanup.

## Find, replace and navigation

- Ctrl+F opens Find; Enter selects the next match, wrapping around the document.
  F3 repeats Find Next from the editor; Shift+F3 searches backwards. Shift+Enter
  searches backwards while the Find/Replace dialog is open.
- Matching ignores ASCII case by default. Click Match case or press Alt+C in the
  dialog to toggle it. A short, single-line editor selection initializes Find.
- Ctrl+H opens Replace. Tab switches between Find and Replace fields. Replace
  changes a matching selection and finds the next match; otherwise it finds a
  match first. Replace all processes non-overlapping matches once, without
  searching text it has just inserted. Both edits use the existing undo mechanism.
- A replacement that would exceed 64 KiB preserves the document and its undo
  state. Find and Replace fields accept up to 255 printable ASCII bytes and
  support text selection and clipboard paste; empty replacement deletes matches.
- Ctrl+G opens Go to Line. Enter a one-based logical line number and press Enter.
  Invalid/out-of-range input keeps the caret in place. Soft wraps do not create
  additional logical line numbers; a trailing newline starts an empty final line.
- Escape or Close dismisses these panels. The document selection remains visible
  behind them. The status indicator reports logical lines and byte columns;
  columns count a tab as one byte rather than its expanded display width.

Explorer opens common text extensions (`.txt`, `.log`, `.cfg`, `.ini`,
`.json`, `.c`, `.cpp`, `.h`) in Notepad by default. Word/Markdown and Excel/CSV files open
in [Quill and Ledger](OFFICE.md) respectively. Right-click any
file and select **Open with...**, then **Notepad** to explicitly edit it.
The same menu offers Open, Copy, Cut, Rename and Delete. Directories have no
Open with handler. Other file types retain Explorer's read-only preview.
Image Viewer, Music Player and Archive Manager handle their own file types.
Explorer respects saved file associations.

ABI 5 adds `OPEN_WITH` (216), taking an app path and document path, and
`DOCUMENT_PATH` (215), which copies that task's launch document into a caller
buffer and returns its length, or zero for a normal launch. Paths are copied
into each task before scheduling, so simultaneous launches do not share a
temporary file. Document handlers must be GUI packages. Existing `LAUNCH`
(213), `SPAWN` and all earlier package ABIs retain their signatures.
Mouse events now forward right/middle button transitions to native clients
as button values 2/4, alongside the existing left button value 1.

Run `make test-notepad test-explorer` in the documented WSL/Linux environment.
The tests exercise real editor/input code with mocked syscalls and Explorer
operations against a sandbox, including save/read failures, unsaved prompts,
selection, overlapping edits, limits, document handoff, find/replace wrap and case
behavior, atomic replacement-limit rejection, go-to-line and resize rendering.
History checks cover grouping and pauses, both redo shortcuts, selection
direction, branching, ring eviction, full-size documents, save checkpoints and
failed saves. Incremental repaint checks include undo/redo on large documents.
The editor runner writes `.storage-test/notepad-host.png` plus File menu, Open
Save As, line-number and replacement-dialog captures for visual inspection. The common picker implementation
is in `user/native_file_dialog.h` for reuse by other native apps.
These [common dialogs](FILE_DIALOGS.md) use the Explorer icon, independent of
the app that opens them. Notepad requires ABI 7 for the shared text clipboard.
