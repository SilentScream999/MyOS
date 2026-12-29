"""Build pinned boot files in a private temporary directory with an external signing key."""
from hashlib import blake2b
from contextlib import contextmanager
import os
import sys
from pathlib import Path
import shutil
import subprocess as sp

ROOT = Path(__file__).resolve().parents[1]
EFI = 'EFI/BOOT/BOOTX64.EFI'
CHILD = 'EFI/BOOT/LIMINE.EFI'


@contextmanager
def signing_key(path):
    if str(path) != '-':
        yield path.resolve()
        return
    # The Windows wrapper supplies a PEM over stdin. Only sbsign needs
    # to open it. No named private key file is created on either disk.
    with os.fdopen(os.memfd_create('wyzar-signing'), 'wb') as stream:
        key = sys.stdin.buffer.read(16385)
        if len(key) > 16384 or not key.startswith(b'-----BEGIN PRIVATE KEY-----'):
            raise ValueError('Expected a PKCS#8 PEM signing key on stdin')
        stream.write(key)
        stream.flush()
        del key
        yield Path(f'/proc/{os.getpid()}/fd/{stream.fileno()}')


def sign(tmp, binary, key, cert):
    signed = tmp / 'signed.efi'
    sp.run(['sbsign', '--key', key, '--cert', cert,
            '--output', signed, binary], check=True)
    sp.run(['sbverify', '--cert', cert, signed], check=True)
    return signed.read_bytes()


def boot_files(tmp, key=None, cert=None, *, gb203_test=False):
    files = {'boot/wyzar': (ROOT / 'wyzar').read_bytes(),
             'boot/initrd.tar': (ROOT / 'initrd.tar').read_bytes(),
             'boot/init.elf': (ROOT / 'build/init.elf').read_bytes()}
    config = ['timeout: 0', 'editor_enabled: no', 'hash_mismatch_panic: yes',
              'quiet: yes' if key is None else 'serial: yes',
              '/WyzarOS', '    protocol: limine']
    for path, data in files.items():
        field = 'path' if path == 'boot/wyzar' else 'module_path'
        config.append(f'    {field}: boot():/{path}#{blake2b(data).hexdigest()}')
    if gb203_test:
        config[0] = 'timeout: 10'
        config[3] = 'quiet: no'
        config[4] = '/WyzarOS - Phase 17C automatic graphics + audio (trace on shutdown)'
        boot_entry = config[5:]
        config.append('    cmdline: gb203-shutdown')
        config += ['/RTX 5080 - Phase 17C VRAM check (no DMA)', *boot_entry,
                   '    cmdline: gb203-phase17c-prepare',
                   '/RTX 5080 - Phase 17C 100 FPS - F10 stops (enables DMA)', *boot_entry,
                   '    cmdline: gb203-phase17c-launch',
                   '/RTX 5080 - 8D+8E desktop comparison (enables DMA)', *boot_entry,
                   '    cmdline: gb203-phase17c-desktop',
                   '/RTX 5080 - Phase 17C native refresh - F10 stops (enables DMA)', *boot_entry,
                   '    cmdline: gb203-native',
                   '/WyzarOS - Disable RTX driver (recovery)', *boot_entry,
                   '    cmdline: gb203-off',
                   '/RTX 5080 - Phase 17C live diagnostics with audio (F10 stops)', *boot_entry,
                   '    cmdline: gb203-auto-trace']
    files['limine.conf'] = ('\n'.join(config) + '\n').encode('ascii')
    loader = tmp / 'loader.efi'
    shutil.copyfile(ROOT / 'limine/BOOTX64.EFI', loader)
    sp.run(['cc', '-O2', ROOT / 'limine/limine.c', '-o', tmp / 'limine'], check=True)
    sp.run([tmp / 'limine', 'enroll-config', loader,
            blake2b(files['limine.conf']).hexdigest()], check=True)
    if key is None:
        files[CHILD] = loader.read_bytes()
        files[EFI] = (ROOT / 'build/profiles.efi').read_bytes()
    else:
        files[CHILD] = sign(tmp, loader, key, cert)
        files[EFI] = sign(tmp, ROOT / 'build/wyzarboot.efi', key, cert)
    return files
