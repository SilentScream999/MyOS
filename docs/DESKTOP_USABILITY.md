# Desktop usability

Open **Settings > Taskbar** to choose **Soft** (the default) or **Classic**.
Classic uses beveled app buttons. Soft uses the flat background and rounded
controls from Quick Settings. The desktop selector beside Start follows the
same style as running apps. The Start button has its own independent setting.
Press Ctrl+3 in Settings to open this page. Tab switches between the two
groups and Left or Right changes the selected option. Changes apply immediately
and persist across reboots on writable media. QEMU snapshot changes last only
until the VM exits.

The shell starts with one desktop. Use **New desktop** in
Task View or Win+Ctrl+D to create and switch to another one. Up to 99 desktops
are available per session. Use the chevrons to browse groups of four.
Click the X on a desktop to move its windows to the desktop on its left.
Closing the first desktop moves its windows to the next one. The remaining
desktops are renumbered, and the last desktop has no close button.
Applications stay open when
you switch desktops; their window surfaces and taskbar membership stay with
their desktop. The button beside Start shows the current desktop number. Workspace assignments are
not persisted across reboot.

| Shortcut | Action |
| --- | --- |
| Alt+Tab | Open visual MRU window switcher on current desktop; keep Alt held to browse, release Alt to activate |
| Alt+Shift+Tab | Browse in reverse |
| Esc while holding Alt | Cancel the switch, leaving focus unchanged |
| Win+Tab | Open visual Task View with window previews and desktop cards. Esc dismisses |
| Win+Left / Right | Snap the focused window to the left / right half |
| Win+Up | Maximize |
| Win+Down | Restore from maximized or snapped; otherwise minimize |
| Win+Ctrl+Left / Right | Switch desktop |
| Win+Shift+Left / Right | Move the focused window to adjacent desktop |
| Win+A | Open tray-anchored Quick Settings |
| Win+N | Open session notification history |
| Win+I | Open Settings |
| Tab / arrows, Enter, Esc | Navigate/activate/dismiss Quick Settings and Task View |

Click the overlapping windows beside Start to open Task View.
Each desktop card previews the wallpaper and visible windows in stacking order.
Minimized windows count toward the total but stay out of the thumbnail.
Windows without a readable frame appear as placeholders. Click a preview to switch.
Its window cards show actual aspect-fit snapshots of the compositor's CPU
window surfaces when available (not live video previews); GPU-only render
targets are marked unavailable instead of reading an unsafe VRAM mapping.
Browse with arrows, select with Enter, or click a card. Tab switches focus
to the desktop cards. Left/Right browses desktops and Enter switches.
The cards show the actual number of open windows per desktop. The switcher
pages when more than six windows are open. No application content is copied
to a file or external service by the preview path.

You can also drag a window's title to a screen edge to snap it; top edge
maximizes. Applications whose minimum window width is greater than half the
screen are not snapped. Restoring from an edge snap retains its prior
onscreen rectangle.

Click the grouped network, battery (if available), or audio status area to
open Quick Settings. Tiles open the actual network controls, toggle mute,
open existing power options and open Settings. A real inline slider adjusts
the system mixer; with the slider focused, use Left/Right for 5% steps and
Home/End for 0%/100%. Click/drag the slider for direct control. The battery
details button is enabled only when the battery service detects a battery.
The clock opens a separate Notifications flyout. It records real
Ethernet/Wi-Fi connection transitions and low/critical battery alerts since
this session started. There is no app notification API or persistent history.

Both flyouts and Task View fit the existing resolution-based shell DPI scale,
with layout tests from 640×480 through 3840×2160. Actual GPU-hardware preview
presentation is not yet tested for these new overlays.

Settings already supports wallpaper placement, Start button styles, sound,
network and AboutOS hardware/display information. The shell supports existing
platform-dependent restart, shutdown and sleep. Full application-wide DPI
overrides, system-wide theme palettes, authenticated lock screen, display
mode switching and an application notification API remain planned.


## Start menu

The Start button or standalone Win key opens a stable, search-first home panel.
The 4×3 pinned grid contains real catalog applications. User registrations from
`wiz pin <path-to-app.wiz>` appear first (including unavailable portable pins
whose original media is absent), followed by the built-in favorite apps that
actually exist. Defaults are built-in favorites, not editable user pin records;
existing `wiz pin` / `wiz remove <id>` registration behavior is unchanged.
All Apps opens the real, alphabetically ordered application catalog, with page
arrows, wheel scrolling, Page Up/Down and Home/End. Type to search across all
applications by name/ID, even from the home grid. Press Enter to activate the
highlighted result, or use arrow keys to select a different app. Tab moves
between search, All Apps/Back, the app grid/list, recent cards when available,
Settings and Power. Escape clears a query or closes the menu.

Recently opened shows up to two actual, deduplicated desktop-launch history
entries from this session (those for which the launcher successfully started
the program). These are not fabricated recommendations, recently edited
documents, or persistent history. Click a recent app to launch it again.
The footer contains real Settings and Power actions; it does not pretend to
provide an authenticated profile/account service. The Start panel is responsive
to screen size and preserves the existing Start button styles.
