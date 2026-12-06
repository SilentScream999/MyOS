# Common file dialogs

## Information and progress panels

`user/native_dialog.h` supplies the shared panel style used by Explorer Properties
and Archive Manager Details/Test archive: colours, rounded frame and shadow,
18px titles, 12px label/value rows, wrapping, footer buttons and progress bars.
`NativeDialogRows` stores bounded rows; `NativeDialogLayout` measures the rendered
lines, chooses a content-sized height and caps it to the parent viewport. Long
paths and values wrap rather than disappearing past the right edge. Overflow
scrolls with the wheel, arrows, Page Up/Down or Home/End, with a scrollbar and a
footer outside the scrolling content. Rendering and pointer hit tests share the
same calculated geometry, including after resize or status changes.

Archive extraction uses the same colours, buttons and progress styling in its
compact 540 by 280 form window. Its destination field keeps a one-pixel border;
idle/error status text can wrap over two lines above the progress bar.

## Open and Save As browsers

`user/native_file_dialog.h` provides a reusable Open/Save As browser for any
native C++ app. It depends only on `native_ui.h` and the filesystem/window ABI;
it does not depend on Notepad or a running/installed Explorer process. Include
the header and declare a static `NativeFileDialog` (its bounded listing is too
large for a small stack). Packages using it must declare `abi=7` or later.
Ctrl+C and Ctrl+X copy or cut selected text in the file-name and folder-address
fields. Ctrl+V pastes text from the shared clipboard.
The compact Up and Refresh toolbar buttons use icons and the Explorer border
style. Refresh shares Start's restart artwork. Hover shows a status hint;
Alt+Up goes to the parent, Ctrl+R refreshes, and Up is dimmed at the root.
Toolbar definitions are static constexpr data so the controls also work in
native apps that enter through `_start` without running global C++ constructors.
The address field also accepts full file paths: press Enter to navigate to the
parent folder and highlight the file, then Open/Save to confirm. Relative and
double-quoted paths work, including spaces. Explicit paths can reveal files
hidden by the active filter. In Save As, a new file path selects its existing
parent folder and fills in the new filename. Missing paths leave the browser open.

Call `dialog.show(false, "/home/")` to open a file, or
`dialog.show(true, "/home/Untitled.txt")` to choose a save destination. The
optional initial path determines the starting folder and filename. A false
return means a window/surface could not be created or the window-role API is
unavailable. Render when `dialog.dirty` is true using `dialog.render()`.

Poll window events for `dialog.window` and pass them to
`dialog.event(event, frame)`, with `frame` advancing at roughly 60 Hz. It returns:

- `WAIT`: continue processing browser input.
- `ACCEPT`: `dialog.result` contains the chosen absolute path. Open mode
  requires an existing regular file; save mode also permits a new name.
- `CANCEL`: leave the app's current document unchanged.

The calling app reads or writes the chosen path, handles overwrite confirmation,
and calls `dialog.hide()` when finished. If an operation fails, keep the browser
open and call `dialog.tell("Error message")`. The picker never writes files.
Suspend document input while the picker is open. The caller owns its window,
handles events and retains its ordinary process/cleanup behavior.

The shared browser automatically sets `WIN_ROLE_FILE_DIALOG` through syscall
209. If the app currently owns keyboard focus, assigning this role raises and
focuses the dialog immediately. A background app does not steal focus.
The window manager uses the system `explorer` theme icon for its title bar
and taskbar, regardless of the calling app's executable or package icon. Ordinary
windows keep their app icon. Resources are loaded by the existing background
worker and cached; renderers do no filesystem work. Ownership and the executable
identity remain those of the caller. Syscall 209 rejects other apps' windows,
system windows and unknown roles; role 0 restores the normal app icon.

`dialog.show_folder(initial_folder)` selects an existing folder. It lists only
subfolders, retains the Explorer dialog role and returns the same ACCEPT/CANCEL
results as Open/Save As. Select folder chooses the current folder or the selected
subfolder; Ctrl+Enter does the same. Ordinary Enter/double-click browses folders.
The address and Folder fields accept existing absolute/relative folder paths;
regular files are refused. The filter button is fixed to Folders only. Cancelling
returns no path change and performs no writes. Reusing `show(false, ...)` or
`show(true, ...)` resets folder mode.

Archive Manager uses folder mode for both extraction dialogs and renders the
picker through the same event/tick/render contract as other apps. The compact
confirmation remains a separate 540 by 280 window; opening Browse starts no
extraction.

`tests/notepad_test.cpp` exercises the shared picker lifecycle and role request.
`tests/resources_test.cpp` verifies Explorer icon selection without an Explorer
executable and reuses the decoded icons without additional reads.
