"""Package a standalone UEFI diagnostic. Never update the WyzarOS disk."""
from pathlib import Path
import struct
from make_usb_image import Fat16Image, START, SECTOR


def main():
    build = Path(__file__).resolve().parent.parent / 'build'
    sectors = 65536
    boot = Fat16Image(sectors, 'WYZARTPM', START)
    boot.add('EFI/BOOT/BOOTX64.EFI', (build / 'tpmcheck.efi').read_bytes())
    prefix = bytearray(START * SECTOR)
    struct.pack_into('<B3sB3sII', prefix, 446, 0, b'\xfe' * 3, 0xef, b'\xfe' * 3, START, sectors)
    prefix[510:512] = b'\x55\xaa'
    with (build / 'tpm-probe.img').open('wb') as image:
        image.write(prefix)
        image.write(boot.data)


if __name__ == '__main__':
    main()
