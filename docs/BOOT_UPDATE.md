# Fast physical kernel iteration (boot-only updater)

The regular image is a 513 MiB raw disk, consisting of a 1 MiB prefix, 256 MiB
WYZARBOOT (FAT EFI partition) and 256 MiB WYZARDATA (ext4 seed). On larger
sticks Wyzar may provision an expanded root in the unused tail, without
changing the FAT partition. Optional NVIDIA firmware consumes WYZARDATA space,
not the FAT boot partition.

If you are only modifying the kernel (e.g. window manager or driver changes)
and your current installed userland is compatible, you do not need to write
the whole raw image. The updater checks the old and new complete pinned boot
sets, refuses changed initrd/init.elf or an altered profile wrapper, makes a
host backup first, and replaces only changed boot files. It does not inspect,
touch or reformat WYZARDATA, the partition table, or user documents.

## Stage

On WSL/Linux from the checkout after `make all`:

```bash
python3 tools/usb_boot_update.py stage .storage-test/boot-bundle-01
```

The bundle directory must be new. The command enrolls Limine's config digest
over the matching kernel/modules (using the same builder as the normal image)
and records hashes. Keep the bundle private and local. Do not use a separately
signed or diagnostic image with this utility.

## Plan and install (Windows)

Shut Wyzar down before moving the stick back to Windows. Close QEMU and dismount WYZARDATA if mounted elsewhere; never update running media. If WYZARBOOT is
accessible with its own drive letter, use that exact drive letter. If Windows
does not expose the partition, stop: do not use `mountvol /S` (that can mount
your computer's own EFI system partition), and do not assign an unverified
disk. The updater verifies a non-system USB disk and FAT label WYZARBOOT before
any physical-volume action. It does not assign a drive letter itself.

From the checkout in PowerShell using Windows Python, substitute the actual
verified USB drive letter. The first command is read-only on the USB volume.

```powershell
python tools/usb_boot_update.py plan .storage-test/boot-bundle-01 E:\
python tools/usb_boot_update.py apply .storage-test/boot-bundle-01 E:\ .storage-test/boot-rollback-01
```

Review the list and byte count from plan; explicitly choose to run apply only on the verified USB volume. Keep the unique
rollback directory on your host (not on the USB). Do not unplug, boot, or
change the stick during this process. Replacement is per file, **not an
atomic generation switch**. If anything is interrupted, do not boot the
partially updated stick. Reconnect it, then restore:

```powershell
python tools/usb_boot_update.py restore E:\ .storage-test/boot-rollback-01
```

Restore verifies the backed-up complete set, and refuses to overwrite a later
unrelated version. Readback verifies actual bytes and the pinned config hashes.
When complete, safely eject the volume. A full raw image and its backup remain
the recovery fallback.

## App updates and limitations

For app-only development when the application's minimum ABI is supported by
your running kernel, use a portable .wiz package on a separate supported FAT32
or exFAT transfer stick, or use the existing `wiz install` command. See
[App packages](APP_PACKAGES.md). New built-in apps/system helper files or ABI
changes needing newer userland still require a coordinated root update; the
boot-only updater refuses a changed initrd or init ELF rather than quietly
leaving mismatched installed apps.

The updater is tested against actual old/new pinned boot files in disposable
host directories (apply, rollback, damaged bundle refusal and interrupted
write recovery). Real physical media, Windows drive-letter visibility, and
boot of an updated physical stick remain to be verified. No raw physical
device support is introduced.

Run `python3 tests/usb_boot_update_test.py` from a built checkout. These
integration tests use historical USB images in `.storage-test/`. The baseline
is `wyzar-pre-desktop.img`. Individual tests also use `pre-quill-round.img`,
`wyzar-pre-about.img`, `wyzar-pre-flyout.img` and `wyzar-pre-start.img`.
Images are local fixtures and can contain personal data. A missing fixture
skips the affected tests. Check the skip count before reporting coverage.
