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


def main():
    secret = secrets.token_bytes(32)
    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        wire = root / 'wire'
        subprocess.run(['clang++', '-std=c++20', '-I.', 'tests/tpm_capability_wire.cpp',
                        '-o', str(wire)], check=True)
        with boot(root, 'first') as run:
            response = run('send', data=subprocess.check_output([wire]))
            assert subprocess.check_output([wire, 'parse'], input=response).strip() == b'passed, SHA-256 bank active'
            print('PASS: simulated TPM accepted the kernel capability query and returned an active SHA-256 bank')
            run('createpolicy', '--policy-pcr', '-l', 'sha256:16', '-L', 'policy')
            run('create', '-C', 'parent', '-i', '-', '-u', 'pub', '-r', 'blob',
                '-a', 'fixedtpm|fixedparent', '-L', 'policy', data=secret)
            assert secret not in (root / 'blob').read_bytes()
        with boot(root, 'first') as run:
            run('load', '-C', 'parent', '-u', 'pub', '-r', 'blob', '-c', 'child')
            run('flushcontext', '-t')
            run('unseal', '-c', 'child', reject=True)
            run('flushcontext', '-t')
            assert run('unseal', '-c', 'child', '-p', 'pcr:sha256:16') == secret
            run('flushcontext', '-t')
            run('pcrextend', '16:sha256=' + 'ab' * 32)
            run('unseal', '-c', 'child', '-p', 'pcr:sha256:16', reject=True)
        with boot(root, 'second') as run:
            run('load', '-C', 'parent', '-u', 'pub', '-r', 'blob', '-c', 'child', reject=True)
    print('PASS: simulated TPM reboot unlock, policy required, changed PCR and other TPM rejected')


if __name__ == '__main__':
    main()
