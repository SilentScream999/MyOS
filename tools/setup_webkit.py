"""Install a private WebKit compiler and C++ headers for x86-64 Ubuntu 22.04 WSL."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import tempfile

DEST = Path(__file__).resolve().parents[1] / '.storage-test/browser/toolchain'
LLVM = 'https://apt.llvm.org/jammy/pool/main/l/llvm-toolchain-20/'
VERSION = '20.1.8~++20250708082409+6fb913d3e2ec-1~exp1~20250708202428.132'
DIGESTS = {
    'clang-20': '51bdb50d21a3ef8589afc777f94d7c24331ee4d646e13dcff7b1dbad00113dc4',
    'libclang-common-20-dev': '5ee802ea28796d838714ecfcb0d42a64e88a313eb364fe408a7d3857e6157327',
    'libclang-cpp20': 'd7e30ff245dee201f2ad974e98a626685183743afe36a2eaba41670c47dc013a',
    'libllvm20': '115548ed7c4d2fc69eebdd18f361a5edc1bd0bb37777792554bfa4675ba51bd6',
}
PACKAGES = [(f'{LLVM}{name}_{VERSION}_amd64.deb', digest) for name, digest in DIGESTS.items()]
PACKAGES.append(('https://deb.debian.org/debian/pool/main/g/gcc-14/libstdc++-14-dev_14.2.0-19_amd64.deb',
                 '4b962fac5f1af0bd8b1b3f97e0f47b9d8e9a79e88802143f00ebfbd78ad87a7b'))


def install(cache, dest):
    if dest.exists():
        raise SystemExit(f'{dest} exists. Choose an empty destination with --dest.')
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as folder:
        stage = Path(folder) / 'sdk'
        for url, digest in PACKAGES:
            name = url.rsplit('/', 1)[1]
            print(f'Verifying {name}', flush=True)
            if cache:
                package = cache / name
            else:
                package = Path(folder) / name
                subprocess.run(['curl', '--fail', '--location', '--proto', '=https',
                                '--retry', '2', '-o', package, url], check=True)
            if hashlib.sha256(package.read_bytes()).hexdigest() != digest:
                raise SystemExit(f'Checksum mismatch in {name}')
            # Extract data only. Do not run package maintainer scripts.
            subprocess.run(['dpkg-deb', '-x', package, stage], check=True)
        prefix = stage / 'usr'
        subprocess.run([prefix / 'bin/clang++-20', '--version'], check=True,
                       env={'LD_LIBRARY_PATH': str(prefix / 'lib/x86_64-linux-gnu')})
        stage.rename(dest)
    print(f'WebKit compiler ready in {dest}/usr')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cache', type=Path, help='use local .deb files instead of downloading')
    parser.add_argument('--dest', type=Path, default=DEST)
    args = parser.parse_args()
    install(args.cache, args.dest)
