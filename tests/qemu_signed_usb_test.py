"""Validate the actual signed USB read-only. Only modify disposable OVMF stores."""
from pathlib import Path
import subprocess
import tempfile
import uuid
from qemu_secure_boot_test import ROOT, EFI, check, provision, sign


def main():
    image = ROOT / 'wyzar-signed.img'
    cert = ROOT / 'build/secure-boot/usb-v1.pem'
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        provision(root)
        check(root, None, 'unenrolled signer', image=image)
        updated = root / 'added.fd'
        subprocess.run(['virt-fw-vars', '-i', root / 'vars.fd', '-o', updated,
                        '--add-db', str(uuid.uuid4()), cert, '--no-microsoft', '--sb'], check=True)
        check(root, None, 'OS', image=image, variables=updated)
        original = sign(root, ROOT / 'build/tpmcheck.efi', root / 'test.key', root / 'test.pem')
        check(root, {EFI: original}, 'probe', variables=updated)
        print('PASS: existing signer still trusted after adding WyzarOS')


if __name__ == '__main__':
    main()
