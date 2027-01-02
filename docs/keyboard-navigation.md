# Wyzar keyboard navigation

Use Ctrl+Esc or tap the Windows key to open Start. Type an app name and press Enter. Win+T or Ctrl+Alt+Space focuses Start on the taskbar. Tab and Shift+Tab move forward and back, arrows move within groups, Enter or Space activates a focused action, and Esc backs out. Alt+F4 asks the foreground window to close and respects unsaved work. Alt+Tab switches apps. Win+Tab opens Task View. Win+Left/Right snaps a window, Win+Up maximizes, and Win+Down restores or minimizes.

## Coverage

These results separate interactive guest checks from host tests and untested functions. All guest checks used QEMU keyboard events with a snapshot of the regular 513 MiB image. The final build completed 23 extended checks directly from USB and 30 standard checks via ISO. The mouse device was present and received no input from the test.

| Area | Keyboard path | Evidence and limits |
| --- | --- | --- |
| Start and taskbar | Win+T, Right, Shift+Tab, Enter, Tab twice. Ctrl+Esc and type to search. | Guest focus on Task View button, Start tiles and app launches. Overflow untested. Used Ctrl+Alt+Space, Shift+Tab twice, Enter, Tab twice and Enter to open Power. Esc dismissed it. No shutdown, sleep or restart was selected for execution. |
| Settings | Win+I, Esc or F6 for categories, arrows and Enter. Ctrl+1 through Ctrl+5 jump to pages. Esc can first cancel a job. | Guest AboutOS and Wallpaper focus. Host tests cover wallpaper, network and About actions. Live hardware changes untested. |
| Quick Settings and notifications | Win+A, Win+N, Tab or arrows, Esc. Left and Right adjust volume on the slider. Notifications are read-only. | Guest focus in both panels. No real Wi-Fi adapter in QEMU. |
| Wi-Fi | From Quick Settings choose network. Tab through networks and actions. Type into the password field. Tab reaches Connect, Cancel and optional automatic connection. Space changes a saved password when its button is focused. | Sanitized host test with synthetic rows covers selection, password input, short input rejection, clearing on cancel and submission. Network scans and associations unverified on hardware. F6 returns to Settings categories from the Network page. |
| Window switching | Win+Tab, arrows, Tab between windows and desktops. Alt+Tab, Alt+Shift+Tab. | Guest Task View and Alt+Tab back to Notepad. Multiple desktops and reverse switching untested in this run. |
| Shared Open and Save As | Ctrl+L for address, Alt+Up for parent, Ctrl+R to refresh. Tab through address, places, files, name, format/filter, confirmation and cancel. Arrow through lists. | Guest saved and reopened /home/kbd93.txt in the disposable snapshot. Host tests exercise reverse traversal and skipping Discard on overwrite. |
| Notepad | Alt+F/E/V/H opens menus. Tab, Shift+Tab, arrows, Enter or Space. Ctrl+O and Ctrl+S open pickers. | Guest menu, save, reopen, Alt+F4, Shift+Tab to Discard, Esc back to edited document. Host editing and save tests passed. |
| Quill and Ledger | Alt+F/E/V/H, arrows, Tab, Enter. F6 enters the ribbon. Tab, Shift+Tab and arrows move among visible controls. Shift+F6 from the document goes to Format when expanded. In compact mode use the View menu for Format. Esc returns to editing. In the editor Tab inserts a tab. In Ledger Tab and Shift+Tab move between cells. | Guest File menus and Ledger cell navigation. Host Office tests cover editing, formatting and saves. Guest focus on ribbon commands, font choices, style and border controls. Host tests exercise forward and reverse movement and exiting through Done. Not every style, palette value or drag operation was tested. |
| File Explorer | Tab cycles file list, address and search. Arrows select. Enter or Space opens. F6 cycles sidebar, toolbar and list. Shift+F6 reverses. Use arrows or Tab within groups. Home and End jump to Home and Trash in the sidebar. Left or Right collapses or expands Devices. Alt+C or Shift+F10 opens the selection menu. Alt+M opens More, Alt+V opens View. | Guest list, address and More menu. Host Explorer suite passed, including keyboard opening of a simulated mounted camera and a pinned folder. Guest checked Applications, Devices, Trash, Refresh, context menu and Properties. The guest had no removable drives or pinned favorites. Destructive context actions were not exercised. |
| File Search | Tab or Shift+Tab between inputs and results. Enter opens, Alt+Enter opens the containing folder. | Guest found /home/run.zip and opened it in Archive Manager. Host search tests passed. |
| Archive Manager | F6 enters the toolbar or extraction controls. Use arrows or Tab and Enter or Space. Ctrl+O opens ZIPs. Alt+Enter opens Details. | Guest tested toolbar, More menu and Details. Host tests exercise extraction. Guest extraction untested. |
| Browser | F6 focuses the address. Tab through Back, Forward, Reload and tab strip. Left and Right select a tab on the strip. Ctrl+L edits the address. | Guest tested Back and tab strip focus offline. Website controls and online navigation untested. |
| Image Viewer, Music Player, Screenshot | Tab into toolbar. Arrows, Enter or Space, Esc to leave. Existing app keys still work outside toolbar navigation. | Image Viewer focus, Open and Alt+Tab back to the picker verified. Music Player, media playback, device output and drag-based capture regions untested. |
| Task Manager | Tab between Processes and Performance. Up/Down move or scroll. Left/Right switch details or CPU/GPU. Enter toggles a process group or CPU grid. | Guest process list focus. Detailed performance and process actions untested. |
| Video | Tab through controls, Up/Down for volume, Left/Right for seek or focused volume. Esc leaves fullscreen. | Built. Playback, fullscreen and accelerated presentation untested. |
| Other apps | Alt+F4 and window switching are shell actions. Terminal retains normal input. | No blanket keyboard coverage claim for browser content, games, diagnostics, custom controls or third-party apps. No keyboard emulation of arbitrary dragging. |

## Reproduction

Run from the repository root in WSL with QEMU, OVMF, nm and the normal toolchain.

```sh
make -j8 iso
python3 tests/qemu_keyboard_navigation.py
python3 tests/qemu_keyboard_navigation.py --iso
python3 tests/qemu_keyboard_navigation.py --extended
python3 tests/run_desktop_tools_tests.py
clang++ -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/wifi_networks_test.cpp -o .storage-test/key-wifi
.storage-test/key-wifi
make test-notepad test-office test-explorer
python3 tests/run_desktop_capture_tests.py
```

The first guest test uses the embedded kernel on wyzar-usb.img. The second uses wyzar.iso with the same USB image as storage. The harness uses Q35, 1536 MiB, CPU max, OVMF, xHCI, 1280x800, no network and snapshot mode. The extended test assumes the existing /home/run.zip fixture. It opens the power flyout for dismissal only. Captures go to .storage-test/keys-usb, .storage-test/keys-iso and .storage-test/keys-usb-extended. The test checks focused window titles and popup state. Inspect screenshots to verify control focus and document contents. Timings depend on host speed.
