"""Offline feasibility test only. Requires swtpm and tpm2-tools with swtpm TCTI.

No hardware fallback. The synthetic PCR represents a future boot measurement,
not a production policy. Only sealed blobs survive between test boots.
"""
from contextlib import contextmanager
from pathlib import Path
from tempfile import TemporaryDirectory
import secrets
import subprocess
import time


@contextmanager
def boot(root, machine):
    state = root / machine
    state.mkdir(exist_ok=True)
    sock = root / 'sim'
    with subprocess.Popen([
        'swtpm', 'socket', '--tpm2', '--tpmstate', f'dir={state}',
        '--ctrl', f'type=unixio,path={sock}.ctrl',
        '--server', f'type=unixio,path={sock}', '--flags', 'not-need-init'
    ]) as sim:
        try:
            for _ in range(100):
                if sock.exists() and Path(f'{sock}.ctrl').exists():
                    break
                time.sleep(.02)
            else:
                raise RuntimeError('Simulator unavailable')

            def run(command, *args, data=None, reject=False):
                result = subprocess.run(
                    ['tpm2_' + command, '-T', f'swtpm:path={sock}', *args],
                    cwd=root, input=data, capture_output=True)
                if reject:
                    assert result.returncode and not result.stdout, command
                elif result.returncode:
                    raise RuntimeError(result.stderr.decode())
                return result.stdout

            run('startup', '-c')
            run('createprimary', '-C', 'o', '-G', 'ecc', '-g', 'sha256', '-c', 'parent')
            run('flushcontext', '-t')
            yield run
        finally:
            sim.terminate()
            sim.wait(timeout=5)


def exercise(wire, root, bank):
    if bank == 'sha1':
        # Only the disposable simulator receives this test fixture.
        with boot(root, 'first') as run:
            run('pcrallocate', 'sha1:all+sha256:none+sha384:none+sha512:none')
            run('shutdown', '-c')
    selection = f'{bank}:16'
    other = 'sha1' if bank == 'sha256' else 'sha256'
    secret = secrets.token_bytes(32)
    with boot(root, 'first') as run:
        response = run('send', data=subprocess.check_output([wire]))
        request = subprocess.check_output([wire, 'read'], input=response)
        subprocess.run([wire, 'validate', bank], input=run('send', data=request), check=True)
        print('PASS: simulated TPM boot PCR selection and read', bank)
        run('createpolicy', '--policy-pcr', '-g', 'sha256', '-l', selection, '-L', 'policy')
        run('create', '-C', 'parent', '-i', '-', '-u', 'pub', '-r', 'blob',
            '-a', 'fixedtpm|fixedparent', '-L', 'policy', data=secret)
        assert secret not in (root / 'blob').read_bytes()
    with boot(root, 'first') as run:
        run('load', '-C', 'parent', '-u', 'pub', '-r', 'blob', '-c', 'child')
        run('flushcontext', '-t')
        run('unseal', '-c', 'child', reject=True)
        run('flushcontext', '-t')
        run('unseal', '-c', 'child', '-p', f'pcr:{other}:16', reject=True)
        run('flushcontext', '-t')
        assert run('unseal', '-c', 'child', '-p', 'pcr:' + selection) == secret
        run('flushcontext', '-t')
        run('pcrextend', f'16:{bank}=' + 'ab' * (32 if bank == 'sha256' else 20))
        run('unseal', '-c', 'child', '-p', 'pcr:' + selection, reject=True)
    with boot(root, 'second') as run:
        run('load', '-C', 'parent', '-u', 'pub', '-r', 'blob', '-c', 'child', reject=True)
    print('PASS: simulated TPM reboot unlock, policy required, changed PCR and other TPM rejected')


def main():
    with TemporaryDirectory() as tmp:
        wire = Path(tmp) / 'wire'
        subprocess.run(['clang++', '-std=c++20', '-I.', 'tests/tpm_capability_wire.cpp',
                        '-o', str(wire)], check=True)
        for bank in ('sha256', 'sha1'):
            root = Path(tmp) / bank
            root.mkdir()
            exercise(wire, root, bank)


if __name__ == '__main__':
    main()
