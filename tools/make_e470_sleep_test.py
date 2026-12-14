"""Build a recovery USB image with an opt-in, pre-mount E470 S3 test."""
from pathlib import Path
import struct
import tempfile

from make_usb_image import BOOT_SECTORS, START, SECTOR, Fat16Image


def main():
    root = Path(__file__).resolve().parents[1]
    boot = Fat16Image(BOOT_SECTORS, 'WYZARTEST', START)
    # First file, cluster 2. The probe verifies its directory entry and
    # placeholder before filling this one preallocated sector.
    boot.add('DISPLAY.TXT', b'Wyzar E470 display report v1 - awaiting wake\r\n'.ljust(SECTOR, b' '))
    config = 'timeout: 8\n'
    for title, kernel, cmdline in (
        ('WyzarOS recovery', 'wyzar', ''),
        ('E470 S3 wake test - press power to wake', 'probe', 'e470-s3-boot-test'),
        ('E470 wake handoff - reboot on wake', 'probe', 'e470-s3-handoff'),
        ('E470 wake handoff - power off on wake', 'probe', 'e470-s3-poweroff'),
        ('E470 kernel wake - restart after 15 seconds', 'probe', 'e470-s3-kernel-restart'),
        ('E470 kernel return - power off', 'probe', 'e470-s3-stack-off'),
        ('E470 wake complete - power off', 'probe', 'e470-s3-kernel-off'),
        ('E470 keyboard and timer - timed power off', 'probe', 'e470-s3-devices'),
        ('E470 display scanout - timed power off', 'probe', 'e470-s3-scanout'),
        ('E470 display planes - timed power off', 'probe', 'e470-s3-planes'),
        ('E470 save display report to USB', 'probe', 'e470-s3-report'),
        ('E470 restore Intel display on wake', 'probe', 'e470-s3-restore'),
        ('E470 desktop sleep - Start menu test', 'probe', 'e470-s3-desktop'),
        ('E470 desktop sleep - Intel GPU', 'probe', 'e470-s3-desktop-gpu'),
    ):
        config += (f'/{title}\n    protocol: limine\n    path: boot():/boot/{kernel}\n'
                   '    module_path: boot():/boot/initrd.tar\n    module_path: boot():/boot/init.elf\n')
        if cmdline:
            config += f'    cmdline: {cmdline}\n'
    boot.add('limine.conf', config.encode())
    for path, source in (
        ('EFI/BOOT/BOOTX64.EFI', 'limine/BOOTX64.EFI'),
        ('boot/wyzar', 'wyzar'), ('boot/probe', '.storage-test/wyzar-s3-probe'),
        ('boot/initrd.tar', 'initrd.tar'), ('boot/init.elf', 'build/init.elf'),
    ):
        boot.add(path, (root / source).read_bytes())
    mbr = bytearray(SECTOR)
    struct.pack_into('<B3sB3sII', mbr, 446, 0, b'\xfe\xff\xff', 0xef, b'\xfe\xff\xff', START, BOOT_SECTORS)
    mbr[510:] = b'\x55\xaa'
    with tempfile.TemporaryDirectory(dir=root) as work:
        image = Path(work) / 'wyzar-e470-sleep-test.img'
        with image.open('wb') as out:
            out.write(mbr)
            out.seek(START * SECTOR)
            out.write(boot.data)
        image.replace(root / image.name)


if __name__ == '__main__':
    main()
