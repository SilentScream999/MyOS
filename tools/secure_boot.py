"""Build pinned boot files in a private temporary directory with an external signing key."""
from hashlib import blake2b
from pathlib import Path
import shutil
import subprocess as sp

ROOT = Path(__file__).resolve().parents[1]
EFI = 'EFI/BOOT/BOOTX64.EFI'
CHILD = 'EFI/BOOT/LIMINE.EFI'


def sign(tmp, binary, key, cert):
    signed = tmp / 'signed.efi'
    sp.run(['sbsign', '--key', key, '--cert', cert,
            '--output', signed, binary], check=True)
    sp.run(['sbverify', '--cert', cert, signed], check=True)
    return signed.read_bytes()


def boot_files(tmp, key, cert):
    files = {'boot/wyzar': (ROOT / 'wyzar').read_bytes(),
             'boot/initrd.tar': (ROOT / 'initrd.tar').read_bytes(),
             'boot/init.elf': (ROOT / 'build/init.elf').read_bytes()}
    config = ['timeout: 0', 'editor_enabled: no', 'hash_mismatch_panic: yes',
              'serial: yes', '/WyzarOS', '    protocol: limine']
    for path, data in files.items():
        field = 'path' if path == 'boot/wyzar' else 'module_path'
        config.append(f'    {field}: boot():/{path}#{blake2b(data).hexdigest()}')
    files['limine.conf'] = ('\n'.join(config) + '\n').encode('ascii')
    loader = tmp / 'loader.efi'
    shutil.copyfile(ROOT / 'limine/BOOTX64.EFI', loader)
    sp.run(['cc', '-O2', ROOT / 'limine/limine.c', '-o', tmp / 'limine'], check=True)
    sp.run([tmp / 'limine', 'enroll-config', loader,
            blake2b(files['limine.conf']).hexdigest()], check=True)
    files[CHILD] = sign(tmp, loader, key, cert)
    files[EFI] = sign(tmp, ROOT / 'build/wyzarboot.efi', key, cert)
    return files
