"""Disposable Secure Boot test. Never use these keys or images on real hardware."""
from contextlib import ExitStack
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess as sp
import sys
import tempfile
import time
import uuid

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from make_usb_image import Fat16Image, START, SECTOR, BOOT_SECTORS

OVMF = Path('/usr/share/OVMF')
from secure_boot import EFI, CHILD, sign, boot_files


def provision(tmp):
    key, cert = tmp / 'test.key', tmp / 'test.pem'
    sp.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-sha256',
            '-nodes', '-days', '1', '-subj', '/CN=WyzarOS disposable VM test/',
            '-keyout', key, '-out', cert], check=True, stderr=sp.PIPE)
    owner = str(uuid.uuid4())
    sp.run(['virt-fw-vars', '-i', OVMF / 'OVMF_VARS_4M.fd', '-o', tmp / 'vars.fd',
            '--set-pk', owner, cert, '--add-kek', owner, cert,
            '--add-db', owner, cert, '--sb', '--no-microsoft'], check=True)


def disk(path, files, tamper=None):
    boot = Fat16Image(BOOT_SECTORS, 'WYZARTEST', START)
    for name, data in files.items():
        if name == tamper:
            # Alter a single byte after signing without changing file length.
            data = data[:-1] + bytes([data[-1] ^ 1])
        boot.add(name, data)
    prefix = bytearray(START * SECTOR)
    struct.pack_into('<B3sB3sII', prefix, 446, 0, b'\xfe'*3, 0xef, b'\xfe'*3, START, BOOT_SECTORS)
    prefix[510:512] = b'\x55\xaa'
    with path.open('wb') as stream:
        stream.write(prefix)
        stream.write(boot.data)


def stop(proc):
    if proc.poll() is None:
        proc.terminate()
        proc.wait(timeout=5)


def qmp(vm, command, **args):
    vm.stdin.write(json.dumps({'execute': command, 'arguments': args}) + '\n')
    vm.stdin.flush()
    while True:
        msg = json.loads(vm.stdout.readline())
        if 'error' in msg:
            raise RuntimeError(msg['error'])
        if 'return' in msg:
            return msg['return']


def check(tmp, files, case, tamper=None, image=None, variables=None):
    with tempfile.TemporaryDirectory(dir=tmp) as work, ExitStack() as cleanup:
        root = Path(work)
        if image is None:
            disk(root / 'test.img', files, tamper)
            image = root / 'test.img'
        shutil.copyfile(variables or tmp / 'vars.fd', root / 'vars.fd')
        sim = sp.Popen(['swtpm', 'socket', '--tpm2', '--tpmstate', f'dir={root}',
                        '--ctrl', f'type=unixio,path={root}/ctrl'])
        cleanup.callback(stop, sim)
        for _ in range(100):
            if (root / 'ctrl').exists():
                break
            time.sleep(.02)
        vm = sp.Popen(['qemu-system-x86_64', '-machine', 'q35,smm=on', '-m', '512M',
                       '-global', 'driver=cfi.pflash01,property=secure,value=on',
                       '-drive', f'if=pflash,format=raw,readonly=on,file={OVMF}/OVMF_CODE_4M.secboot.fd',
                       '-drive', f'if=pflash,format=raw,file={root}/vars.fd',
                       '-display', 'none', '-serial', f'file:{root}/console',
                       '-nic', 'none', '-no-reboot',
                       '-qmp', 'stdio', '-device', 'qemu-xhci',
                       '-drive', f'if=none,id=boot,file={image},format=raw,readonly=on',
                       '-device', 'usb-storage,drive=boot,bootindex=1',
                       '-chardev', f'socket,id=ctrl,path={root}/ctrl', '-tpmdev',
                       'emulator,id=tpm0,chardev=ctrl', '-device', 'tpm-crb,tpmdev=tpm0'],
                      stdin=sp.PIPE, stdout=sp.PIPE, text=True)
        cleanup.callback(stop, vm)
        qmp(vm, 'qmp_capabilities')
        if case == 'OS':
            symbols = sp.check_output(['nm', ROOT / 'wyzar'], text=True)
            address = int(re.search(r'^([0-9a-f]+) . g_klog_buffer$', symbols, re.M)[1], 16)
        for _ in range(90):
            time.sleep(.5)
            log = (root / 'console').read_bytes()
            # OVMF places a cursor-position escape before each Limine character.
            log = re.sub(rb'\x1b\[[0-9;?=]*[A-Za-z]', b'', log)
            if case == 'probe':
                if b'Check complete' in log:
                    if b'Secure Boot: enabled' not in log or b'passed, SHA-256 bank active' not in log:
                        raise AssertionError('Expected Secure Boot and an active SHA-256 PCR bank')
                    break
            elif case == 'unsigned child':
                if b'firmware refused or failed to load LIMINE.EFI' in log:
                    break
            elif case in ('unsigned', 'unenrolled signer'):
                if b'Security Violation' in log and b'Check complete' not in log:
                    break
            elif case == 'OS':
                error = qmp(vm, 'human-monitor-command',
                            **{'command-line': f'memsave 0x{address:x} 65536 "{root}/kernel.log"'})
                if not error and b'[wm] Shell task started inside WM frame.' in (root / 'kernel.log').read_bytes():
                    klog = (root / 'kernel.log').read_bytes()
                    assert b'[boot] Secure Boot and UEFI event log\nenabled\nPCRs 0/4/7 match' in klog, klog[klog.find(b'[boot] Secure Boot'):][:180]
                    break
            elif tamper == 'limine.conf':
                if b'PANIC: !!! CHECKSUM MISMATCH FOR CONFIG FILE' in log and b'System halted' in log:
                    break
            elif (b'PANIC: Blake2b hash for URI' in log and b'does not match!' in log and
                  tamper.encode() in log):
                break
        else:
            raise AssertionError((case, log[-600:]))
        print('PASS:', case, flush=True)


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as temp:
        tmp = Path(temp)
        provision(tmp)
        probe = ROOT / 'build/tpmcheck.efi'
        check(tmp, {EFI: sign(tmp, probe, tmp / 'test.key', tmp / 'test.pem')}, 'probe')
        check(tmp, {EFI: probe.read_bytes()}, 'unsigned')
        files = boot_files(tmp, tmp / 'test.key', tmp / 'test.pem')
        check(tmp, {**files, CHILD: (ROOT / 'limine/BOOTX64.EFI').read_bytes()}, 'unsigned child')
        check(tmp, files, 'OS')
        for path in ('limine.conf', 'boot/wyzar', 'boot/initrd.tar', 'boot/init.elf'):
            check(tmp, files, 'tampered ' + path, path)
