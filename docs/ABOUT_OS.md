# Settings: AboutOS

Open Settings > AboutOS, or press Ctrl+5 while the Settings window is focused.
The page follows the existing desktop theme and supports the 720 x 560 minimum
window size. Tab and Shift+Tab cycle the three action buttons; Ctrl+C copies the
system summary as plain text.

- The OS card identifies the development channel, x86-64 architecture, actual
  kernel compile timestamp and supported package ABI. A formal release number
  is not assigned or implied by this page.
- Processor name comes from CPUID; the topology is the online core/thread count
  reported by the kernel. Incomplete topology does not invent core counts.
- Usable RAM is the kernel physical-memory allocator total, not installed DIMM
  capacity. Graphics and dedicated VRAM use the existing GPU snapshot; no
  unsupported graphics capacity or acceleration is inferred.
- The display resolution uses the desktop state. Storage is free/total capacity
  of the root filesystem, not the physical disk size. Boot mode is the cached
  Limine firmware identity, and uptime is the kernel monotonic tick.
- Unavailable queries display Unavailable. Static hardware and storage refresh
  every five seconds and uptime approximately once per second while the page
  is open. No hardware serials, network credentials or user paths are included
  in the clipboard report.
- Notices opens the bundled component notice index in Notepad. GitHub opens
  the project URL in Browser when clicked; it does not initiate networking
  simply by opening AboutOS.

ABI 45 adds syscall 245, which accepts a writable user pointer and the exact
size of SystemAbout (src/core/system_about.h). Its fixed-size, versioned result
is read-only and range checked. Existing app ABIs continue to work.

The sanitized desktop capture suite includes AboutOS with accelerated and
software graphics, incomplete and unavailable hardware queries, keyboard and
mouse navigation, clipboard and action handling, and compact sizing.
