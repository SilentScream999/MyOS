"""Build JSC's independent, static ICU from the pinned ICU4C source archive."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import hashlib
import os
import subprocess
import sys

archive, sdk, out = (Path(arg).resolve() for arg in sys.argv[1:4])
digest = '588e431f77327c39031ffbb8843c0e3bc122c211374485fa87dc5f3faff24061'
if not archive.is_file() or hashlib.sha256(archive.read_bytes()).hexdigest() != digest:
    raise SystemExit('Set ICU_ARCHIVE to the pinned ICU4C 77.1 source .tgz')
out.mkdir(exist_ok=True, parents=True)
src = out / 'icu/source'
if not (out / '.icu-extracted').exists():
    subprocess.run(['tar', 'xzf', archive, '-C', out, 'icu/source'], check=True)
    (out / '.icu-extracted').touch()
os.environ['LD_LIBRARY_PATH'] = os.pathsep.join(filter(None, [
    str(sdk / 'lib/x86_64-linux-gnu'), os.getenv('LD_LIBRARY_PATH')]))
flags = [sdk / 'bin/clang++-20', '-std=c++20', '-O1', '-DNDEBUG', '-femulated-tls',
         '-fPIC', '-ffunction-sections', '-fdata-sections', '-mno-red-zone',
         '-fno-stack-protector', '-fno-exceptions', '-nostdinc++',
         '-isystem', sdk / 'include/c++/14', '-isystem', sdk / 'include/x86_64-linux-gnu/c++/14',
         '-include', Path(__file__).resolve().parents[1] / 'user/browser/cxx_config.h',
         '-DU_STATIC_IMPLEMENTATION', '-DUCONFIG_NO_FILE_IO=1',
         '-I', src / 'common', '-I', src / 'i18n']
work = out / 'icu-obj'
work.mkdir(exist_ok=True)

def compile_source(path):
    group = path.parent.name
    obj = work / (group + '-' + path.stem + '.o')
    if not obj.exists() or obj.stat().st_mtime < max(path.stat().st_mtime, os.stat(__file__).st_mtime):
        subprocess.run([*flags, '-DU_' + group.upper() + '_IMPLEMENTATION',
                        '-c', path, '-o', obj], check=True)
    return obj

sources = [src / group / name for group in ('common', 'i18n')
           for name in (src / group / 'sources.txt').read_text().split()]
with ThreadPoolExecutor(max_workers=int(sys.argv[4])) as pool:
    objects = list(pool.map(compile_source, sources))
# Use the release's little-endian data directly. Locale data is read-only,
# independent of the host filesystem and available before any I/O.
data = work / 'data.o'
subprocess.run([sdk / 'bin/clang-20', '-c', '-x', 'assembler', '-', '-o', data],
               cwd=src, check=True, text=True, input='''
.section .rodata
.balign 16
.globl icudt77_dat
icudt77_dat:
.incbin "data/in/icudt77l.dat"
.section .note.GNU-stack,"",@progbits
''')
subprocess.run(['ar', 'rcs', out / 'libicu-jsc.a', *objects, data], check=True)
print('Compiled', len(objects), 'ICU common and i18n objects with embedded data')
