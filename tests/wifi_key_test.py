from wifi_tpm_policy_test import boot, TemporaryDirectory, Path, subprocess


def derive(root, run, bank):
    with subprocess.Popen([root / 'wire', str(bank)], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as p:
        while True:
            header = p.stdout.read(10)
            if len(header) != 10:
                raise AssertionError('TPM derivation failed')
            n = int.from_bytes(header[2:6], 'big')
            if header[:2] not in (b'\x80\x01', b'\x80\x02') or n > 1024:
                key = header + p.stdout.read()
                assert len(key) == 32 and any(key) and p.wait() == 0
                return key
            result = run('send', data=header + p.stdout.read(n-10))
            if result[6:10] != bytes(4):
                print('TPM error', header[6:].hex(), result[6:10].hex())
            p.stdin.write(result)
            p.stdin.flush()


with TemporaryDirectory() as tmp:
    root = Path(tmp)
    subprocess.run(['clang++', '-std=c++20', '-I.', 'tests/wifi_tpm_key.cpp', '-o', root/'wire'], check=True)
    with boot(root, 'first') as run:
        key = derive(root, run, 11)
        assert key != derive(root, run, 4)
    with boot(root, 'first') as run:
        assert key == derive(root, run, 11)
        run('pcrextend', '4:sha256='+'ab'*32)
        assert key != derive(root, run, 11)
    with boot(root, 'second') as run:
        assert key != derive(root, run, 11)
    print('PASS: boot key stability, bank, PCR and device separation')
