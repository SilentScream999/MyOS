"""Prepare a fresh Ubuntu 22.04 x86-64 checkout for normal OS builds."""
import argparse
import hashlib
import importlib
import json
import os
from pathlib import Path, PurePosixPath
import platform
import re
import shlex
import shutil
import subprocess
import sys
import tarfile
import tempfile

from setup_webkit import PACKAGES as SDK_PACKAGES, install as install_sdk

ROOT = Path(__file__).resolve().parents[1]
HOST_PACKAGES = (
    'build-essential', 'gcc-11', 'g++-11', 'clang', 'lld', 'binutils', 'make',
    'cmake', 'pkg-config', 'python3', 'perl', 'ruby', 'bison', 'gperf', 'curl',
    'ca-certificates', 'dpkg-dev', 'xz-utils', 'nasm', 'libicu-dev',
    'libglib2.0-dev', 'libxml2-dev', 'libsqlite3-dev', 'zlib1g-dev', 'xorriso',
    'qemu-system-x86', 'qemu-system-gui', 'ovmf', 'e2fsprogs', 'git',
)
# These are the same release inputs verified by the native browser builders.
SOURCES = (
    ('wpewebkit-2.54.5.tar.xz', 'https://wpewebkit.org/releases/wpewebkit-2.54.5.tar.xz',
     'f9b8bad19d2873a5a433b2d69877319ad1d910cb10fce7d35e2ae8ac42f6f77c'),
    ('cairo-1.18.4.tar.xz', 'https://cairographics.org/releases/cairo-1.18.4.tar.xz',
     '445ed8208a6e4823de1226a74ca319d3600e83f6369f99b14265006599c32ccb'),
    ('glib-2.86.5.tar.xz', 'https://download.gnome.org/sources/glib/2.86/glib-2.86.5.tar.xz',
     'ce85a947bb8b3c0204dbeff79aec39bcb46371c6fafb64ba5b8726c71e038d5f'),
    ('libsoup-3.6.6.tar.xz', 'https://download.gnome.org/sources/libsoup/3.6/libsoup-3.6.6.tar.xz',
     '51ed0ae06f9d5a40f401ff459e2e5f652f9a510b7730e1359ee66d14d4872740'),
    ('icu77.tgz', 'https://github.com/unicode-org/icu/releases/download/release-77-1/icu4c-77_1-src.tgz',
     '588e431f77327c39031ffbb8843c0e3bc122c211374485fa87dc5f3faff24061'),
)
SETTINGS = ('WK_SDK', 'JSC_BUILD', 'WEBCORE_BUILD', 'WK_SOURCE',
            'WEBCORE_ARCHIVES', 'ICU_ARCHIVE', 'RUBY', 'WK_JOBS')


def run(command, **kwargs):
    print('+ ' + shlex.join(map(str, command)), flush=True)
    return subprocess.run(command, check=True, **kwargs)


def digest(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest() if hasattr(hashlib, 'file_digest') else _digest(stream)


def _digest(stream):
    value = hashlib.sha256()
    for block in iter(lambda: stream.read(1024 * 1024), b''):
        value.update(block)
    return value.hexdigest()


def download(url, expected, destination):
    """Keep a verified cache entry intact until a verified replacement exists."""
    destination = Path(destination)
    if destination.is_file() and digest(destination) == expected:
        print('Verified cached ' + destination.name, flush=True)
        return
    if not url.startswith('https://'):
        raise ValueError('Downloads must use HTTPS')
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.download-', dir=destination.parent) as folder:
        temporary = Path(folder) / 'download'
        run(['curl', '--fail', '--location', '--proto', '=https', '--proto-redir', '=https',
             '--retry', '2', '--connect-timeout', '30', '--output', temporary, url])
        if digest(temporary) != expected:
            raise ValueError('Checksum mismatch: ' + destination.name)
        temporary.replace(destination)


def extract_release(archive, destination, expected):
    """Atomically extract the verified release without overwriting a source tree."""
    destination = Path(destination)
    if digest(archive) != expected:
        raise ValueError('Checksum mismatch: ' + str(archive))
    marker = destination / '.wyzar-source-sha256'
    if marker.is_file() and marker.read_text().strip() == expected:
        return
    if destination.exists():
        raise ValueError('Refusing to overwrite source directory: ' + str(destination))
    destination.parent.mkdir(parents=True, exist_ok=True)
    top = 'wpewebkit-2.54.5'
    with tempfile.TemporaryDirectory(prefix='.extract-', dir=destination.parent) as folder:
        with tarfile.open(archive) as files:
            members = files.getmembers()
            for member in members:
                path = PurePosixPath(member.name)
                if path.is_absolute() or '..' in path.parts or not path.parts or path.parts[0] != top:
                    raise ValueError('Unsafe archive member: ' + member.name)
                if not (member.isfile() or member.isdir() or member.issym() or member.islnk()):
                    raise ValueError('Unsupported archive member: ' + member.name)
                if member.issym() or member.islnk():
                    target = PurePosixPath(member.linkname)
                    if target.is_absolute():
                        raise ValueError('Unsafe archive link: ' + member.name)
                    parent = path.parent if member.issym() else PurePosixPath('.')
                    target = PurePosixPath(os.path.normpath(str(parent / target)))
                    if not target.parts or target.parts[0] != top or '..' in target.parts:
                        raise ValueError('Unsafe archive link: ' + member.name)
            def source_filter(member, destination):
                boundary = Path(destination) / top
                target = Path(destination) / member.name
                if not target.resolve().is_relative_to(boundary.resolve()):
                    raise ValueError('Unsafe archive destination: ' + member.name)
                if member.issym() or member.islnk():
                    parent = target.parent if member.issym() else Path(destination)
                    if not (parent / member.linkname).resolve().is_relative_to(boundary.resolve()):
                        raise ValueError('Unsafe archive link: ' + member.name)
                if member.issym():
                    # Ubuntu's older filter backport checks symbolic link names
                    # from the archive root. Validate their real relative target
                    # above, then use its permission/ownership filtering normally.
                    filtered = tarfile.data_filter(member.replace(linkname='.'), destination)
                    return filtered.replace(linkname=member.linkname)
                return tarfile.data_filter(member, destination)
            files.extractall(folder, members=members, filter=source_filter)
        tree = Path(folder) / top
        (tree / '.wyzar-source-sha256').write_text(expected + '\n')
        tree.rename(destination)


def checked_path(path):
    path = Path(path).expanduser().resolve()
    if not re.fullmatch(r'/[A-Za-z0-9_./-]+', str(path)):
        raise ValueError('Build paths must use letters, digits, /, _, . and -: ' + str(path))
    return path


def cache_directory(root, base=None):
    base = checked_path(base or Path(os.getenv('XDG_CACHE_HOME', Path.home() / '.cache')) / 'wyzar')
    if 'microsoft' in platform.release().lower() and re.match(r'^/mnt/[a-z]/', str(base) + '/'):
        raise ValueError('Place the build cache on the WSL Linux filesystem, such as ~/.cache/wyzar')
    # Objects embed absolute checkout paths. Separate checkouts must not share them.
    key = hashlib.sha256(str(root.resolve()).encode()).hexdigest()[:12]
    return base / ('webkit-2.54.5-' + key)


def write_config(root, cache, jobs):
    target = root / 'config.local.mk'
    if target.exists():
        print('Keeping existing config.local.mk', flush=True)
        return False
    cache = checked_path(cache)
    text = f'''# Generated by setup.sh. Local settings survive make clean.
OPT ?= -O2
export WK_SDK := {cache}/sdk/usr
export JSC_BUILD := {cache}/jsc
export WEBCORE_BUILD := {cache}/webcore
export WK_SOURCE := {cache}/source/Source
export WEBCORE_ARCHIVES := {cache}/downloads
export ICU_ARCHIVE := {cache}/downloads/icu77.tgz
export RUBY := ruby
export WK_JOBS := {jobs}
export LD_LIBRARY_PATH := $(WK_SDK)/lib/x86_64-linux-gnu$(if $(LD_LIBRARY_PATH),:$(LD_LIBRARY_PATH))
QEMU_NET ?= -netdev user,id=network -device rtl8139,netdev=network
'''
    # Exclusive creation preserves a concurrent/manual local configuration.
    with target.open('x') as stream:
        stream.write(text)
    return True


def make_environment():
    env = os.environ.copy()
    # Setup launches independent, ordered make stages with an explicit job limit.
    for name in ('MAKEFLAGS', 'MFLAGS', 'MAKELEVEL', 'MAKEOVERRIDES', 'CMAKE_GENERATOR'):
        env.pop(name, None)
    return env


def read_settings(root):
    script = shlex.quote(str(Path(__file__).resolve()))
    recipe = ('export ' + ' '.join(SETTINGS) + '\n.PHONY: _wyzar_setup_config\n'
              '_wyzar_setup_config:\n\t@python3 ' + script + ' --print-config\n')
    output = subprocess.check_output(
        ['make', '--no-print-directory', '-s', '--eval=' + recipe, '_wyzar_setup_config'],
        cwd=root, env=make_environment(), text=True)
    settings = json.loads(output)
    for name in SETTINGS:
        if name not in ('RUBY', 'WK_JOBS') and settings[name]:
            settings[name] = str((root / settings[name]).resolve())
    return settings


def missing_packages():
    missing = []
    for package in HOST_PACKAGES:
        result = subprocess.run(['dpkg-query', '-W', '-f=${Status}', package], capture_output=True, text=True)
        if result.returncode or result.stdout.strip() != 'install ok installed':
            missing.append(package)
    return missing


def ensure_host(install):
    if sys.version_info < (3, 10):
        raise ValueError('Python 3.10 or newer is required')
    release = dict(line.split('=', 1) for line in Path('/etc/os-release').read_text().splitlines() if '=' in line)
    if (release.get('ID', '').strip('"') != 'ubuntu' or
            release.get('VERSION_ID', '').strip('"') != '22.04' or platform.machine() != 'x86_64'):
        raise ValueError('Setup currently supports Ubuntu 22.04 x86-64 (native Linux or WSL)')
    missing = missing_packages()
    if not hasattr(tarfile, 'data_filter'):
        missing += ['python3.10', 'libpython3.10-stdlib']
    if missing:
        if not install:
            raise ValueError('Missing host packages: ' + ' '.join(missing) + '. Run ./setup.sh to install them.')
        prefix = [] if os.geteuid() == 0 else ['sudo']
        run(prefix + ['apt-get', 'update'])
        run(prefix + ['apt-get', 'install', '-y', '--no-install-recommends', *missing])
        importlib.reload(tarfile)
    if not hasattr(tarfile, 'data_filter'):
        raise ValueError('Ubuntu Python security updates providing tarfile.data_filter are required')
    for command in ('clang', 'clang++', 'ld.lld', 'gcc', 'g++', 'cmake', 'bison',
                    'gperf', 'ruby', 'icupkg', 'nasm', 'qemu-system-x86_64', 'xorriso', 'debugfs'):
        if not shutil.which(command):
            raise ValueError('Missing host command after package setup: ' + command)


def sdk_ready(sdk):
    required = ('bin/clang-20', 'bin/clang++-20', 'include/c++/14/vector',
                'include/x86_64-linux-gnu/c++/14/bits/c++config.h')
    if not all((sdk / name).is_file() for name in required):
        return False
    env = os.environ.copy()
    env['LD_LIBRARY_PATH'] = str(sdk / 'lib/x86_64-linux-gnu') + ':' + env.get('LD_LIBRARY_PATH', '')
    output = subprocess.check_output([sdk / 'bin/clang++-20', '--version'], env=env, text=True)
    return 'clang version 20.1.8' in output


def check_ready(settings):
    sdk = checked_path(settings['WK_SDK'])
    jsc = checked_path(settings['JSC_BUILD'])
    webcore = checked_path(settings['WEBCORE_BUILD'])
    if not sdk_ready(sdk):
        raise ValueError('WebKit SDK is not ready: ' + str(sdk))
    for path in (jsc / 'support.o', jsc / 'libicu-jsc.a',
                 *(jsc / 'build/lib' / name for name in ('libJavaScriptCore.a', 'libWTF.a', 'libbmalloc.a')),
                 webcore / 'objects.rsp', webcore / 'engine.rsp', webcore / 'page.stripped'):
        if not path.is_file():
            raise ValueError('Incomplete setup; run ./setup.sh to resume. Missing ' + str(path))


def prepare(root, args):
    checked_path(root)
    ensure_host(args.install_host_deps and not args.check)
    if args.check:
        if not (root / 'config.local.mk').is_file():
            raise ValueError('No config.local.mk; run ./setup.sh first')
        check_ready(read_settings(root))
        print('PASS: host prerequisites and configured browser build caches are ready')
        return
    cache = cache_directory(root, args.cache_dir)
    jobs = args.jobs or min(4, os.cpu_count() or 1)
    write_config(root, cache, jobs)
    settings = read_settings(root)
    sdk = checked_path(settings['WK_SDK'])
    jsc = checked_path(settings['JSC_BUILD'])
    webcore = checked_path(settings['WEBCORE_BUILD'])
    archives = checked_path(settings['WEBCORE_ARCHIVES'])
    icu = checked_path(settings['ICU_ARCHIVE'])
    # Older local configurations do not name the unmodified release input.
    if not settings['WK_SOURCE']:
        source = cache / 'source/Source'
        with (root / 'config.local.mk').open('a') as stream:
            stream.write('\n# Unmodified release input for JSC rebuilds.\nexport WK_SOURCE := ' + str(source) + '\n')
        settings['WK_SOURCE'] = str(source)
    source = checked_path(settings['WK_SOURCE'])
    if len({source.parent, jsc, webcore, sdk.parent}) != 4:
        raise ValueError('Use separate source, SDK, JSC and WebCore directories')
    print('Build cache: ' + str(cache), flush=True)
    print('First setup compiles the engine; allow an hour or more depending on hardware. Re-run to resume.', flush=True)
    for name, url, expected in SOURCES:
        download(url, expected, icu if name == 'icu77.tgz' else archives / name)
    if not sdk_ready(sdk):
        for url, expected in SDK_PACKAGES:
            download(url, expected, archives / url.rsplit('/', 1)[1])
        install_sdk(archives, sdk.parent)
    if not (source / 'cmake/OptionsWPE.cmake').is_file():
        extract_release(archives / SOURCES[0][0], source.parent, SOURCES[0][2])
    run(['git', 'submodule', 'update', '--init', '--recursive', '--', 'limine'], cwd=root)
    run(['make', '-C', root / 'limine'], env=make_environment())
    options = ['WK_JOBS=' + str(args.jobs or int(settings['WK_JOBS']))]
    # Configuration/header generation must finish before engine compilation.
    for target in ('webkit-jsc-source', 'webcore-page-worker'):
        run(['make', '-j' + str(args.jobs or int(settings['WK_JOBS'])), target, *options],
            cwd=root, env=make_environment())
    check_ready(read_settings(root))
    print('Setup complete. Run: make clean && make iso && make run', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--install-host-deps', action='store_true', help='install missing Ubuntu packages using sudo')
    parser.add_argument('--check', action='store_true', help='check prerequisites/caches without installing, downloading or building')
    parser.add_argument('--cache-dir', type=Path, help='Linux cache base; default ~/.cache/wyzar, or XDG_CACHE_HOME/wyzar')
    parser.add_argument('--jobs', type=int, help='compiler jobs per build stage (default up to 4)')
    parser.add_argument('--print-config', action='store_true', help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.print_config:
        print(json.dumps({name: os.getenv(name, '') for name in SETTINGS}))
        return
    if args.jobs is not None and args.jobs < 1:
        parser.error('--jobs must be positive')
    try:
        prepare(ROOT, args)
    except (ValueError, OSError, tarfile.TarError, subprocess.CalledProcessError) as error:
        parser.exit(1, 'Setup failed: ' + str(error) + '\nRe-run ./setup.sh after correcting the problem.\n')


if __name__ == '__main__':
    main()
