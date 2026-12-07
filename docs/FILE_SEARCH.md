# File Search

Explorer now has an integrated search bar beside its address bar: Ctrl+F, type
a query, then Enter. Results stay in Explorer and support Open folder location
and Compress to ZIP. Explorer now pages through results in globally sorted
512-row windows without a total 512-result cap. Its loading cancellation keeps
the last complete page. See [Explorer](EXPLORER.md) for controls. Both interfaces
use the shared incremental filename-search engine; the standalone app's limits
and partial-result cancellation below are unchanged.

File Search is also a native, resizable app at `/bin/file_search.wiz`, available from
Start. Enter an absolute folder path and part of a filename, then choose Search
or press Enter. Matching is ASCII case-insensitive and includes files, folders
and hidden items. It searches names, not file contents, and does not interpret
wildcards or regular expressions.

Input fields use a one-pixel outline with the same fill behind text and padding.

The scan visits up to 32 directory entries per update, keeping event processing
and cancellation active between updates. Cancel or Escape keeps partial results.
A new search clears previous results. The status reports matches and items
checked, completion/cancellation, result truncation and skipped folders/items.
Unreadable folders, unsupported paths and depth limits are reported alongside
the results so a partial search is visible.

Click a result or use Tab to focus the list and Up/Down to select. Double-click
or Enter opens it in Explorer, Notepad, Image Viewer, Music Player or Archive
Manager according to its type. Unknown file types are offered to Notepad, whose
text validation may refuse them. These standalone openers currently use built-in
app routing; sharing Explorer's saved extension defaults is tracked in
[NEXT_STEPS](NEXT_STEPS.md). Open folder opens the containing folder in
Explorer. Ctrl+C copies the selected result's absolute path. Ctrl+L focuses the
root field; Ctrl+F focuses the query. Both support selection and clipboard paste.

A scan retains at most 1,024 results, 128 levels of traversal and 255-byte paths.
It reports reaching those limits. It performs no file writes. Directory changes
while scanning can affect results; opening a result can fail if it moved or its
volume was removed. This is a live traversal, not an indexed or snapshot search.

The optional document path supplied through `OPEN_WITH` selects the starting
folder. Explorer also accepts folder document paths, allowing both new tools to
open a requested folder rather than always starting in `/home`.

Build and verification:

```sh
make test-desktop-tools test-explorer
make all
python3 tests/qemu_desktop_tools_test.py
```

Host tests exercise incremental traversal, case folding, nested/hidden entries,
partial cancellation, unreadable folders, depth/path/result bounds, opening and
resized rendering. The diskless QEMU test searches extracted files and opens a
result in Notepad. It uses a disposable ISO and does not attach a saved system disk.
