"""Build WebKit's complete C-loop archives for the development link and host test."""
from pathlib import Path
import os
import shlex
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
source, sdk, output = (Path(arg).resolve() for arg in sys.argv[1:4])
ruby, jobs = sys.argv[4:]
if not (source / 'cmake/OptionsWPE.cmake').is_file() or 'SET_PROJECT_VERSION(2 54 5)' not in (source / 'cmake/OptionsWPE.cmake').read_text():
    raise SystemExit('Set WK_SOURCE to the Source directory of WPE WebKit 2.54.5')
if output == source.parent or source.parent in output.parents:
    raise SystemExit('Use a separate JSC_BUILD directory outside the WebKit source tree')

# Work on a private copy so platform overrides never edit the release tree.
# A new build directory is required when changing the release or SDK.
tree = output / 'wpe'
build = output / 'build'
if not (tree / '.copied').exists():
    shutil.copytree(source.parent, tree, symlinks=True, dirs_exist_ok=True)
    (tree / '.copied').touch()

def write(path, data):
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)

wtf = tree / 'Source/WTF/wtf'
for name in ('PlatformOS.h', 'URL.cpp', 'URLParser.h', 'URLParser.cpp'):
    write(wtf / name, (ROOT / 'third_party/webkit/WTF/wtf' / name).read_bytes())
# The reader URL port does not expose ICU's IDNA transcoder. Do not build
# the optional URL display helper that requires it. Use WebKit's generic
# pressure handler instead of selecting Linux /proc monitoring on WSL.
for name, before, after in (
        ('CMakeLists.txt', '    URLHelpers.cpp', ''),
        ('PlatformJSCOnly.cmake', 'elseif (CMAKE_SYSTEM_NAME MATCHES "Linux")', 'elseif (FALSE)')):
    original = (source / 'WTF/wtf' / name).read_text()
    if original.count(before) != 1:
        raise SystemExit('Unexpected source list in ' + name)
    patched = original.replace(before, after)
    # This file needs memoryStatus(), which the upstream Wyzar config
    # does not expose. The C API never references memoryFootprint().
    patched = patched.replace('        generic/MemoryFootprintGeneric.cpp', '')
    write(wtf / name, patched.encode())

# Nested JS callbacks re-enter CLoop::execute. At -O0 its frame alone
# consumes over 700 KiB on x86-64, exhausting a 4 MiB guest thread.
# Preserve stack slot reuse. Skip LLVM's expensive replication of the
# indirect dispatch branch across the generated opcode handlers.
# Size optimization is the default. Optimize just the interpreter,
# object access, GC visitor and parsing units measured on interactive
# pages. Keep the C loop, non-executable heap and existing stack limit.
speed = b'''
foreach(target JavaScriptCore JavaScriptCoreJIT)
    get_target_property(units ${target} SOURCES)
    foreach(unit IN LISTS units)
        if(unit MATCHES "UnifiedSource-(parser-1|llint-1|heap-7|interpreter-1|runtime-21|runtime-26|runtime-42|bytecompiler-1|bytecode-12)[.]cpp$")
            set_source_files_properties(${unit} PROPERTIES COMPILE_OPTIONS "-O3;-Wframe-larger-than=65536;-Werror=frame-larger-than" SKIP_PRECOMPILE_HEADERS ON)
            message(STATUS "Optimize ${unit}")
        endif()
    endforeach()
endforeach()
'''
llint = Path('JavaScriptCore/CMakeLists.txt')
write(tree / 'Source' / llint, (source / llint).read_bytes() +
      b'\ntarget_compile_options(LowLevelInterpreterLib PRIVATE -O2 "SHELL:-mllvm -disable-early-taildup" "SHELL:-mllvm -disable-tail-duplicate" -Wframe-larger-than=65536 -Werror=frame-larger-than)\n'
      b'set_source_files_properties(parser/Parser.cpp parser/Lexer.cpp PROPERTIES COMPILE_OPTIONS "-O3" SKIP_PRECOMPILE_HEADERS ON)\n' + speed)

def run(*args):
    subprocess.run(args, check=True)

os.environ['LD_LIBRARY_PATH'] = os.pathsep.join(filter(None, [
    str(sdk / 'lib/x86_64-linux-gnu'), os.getenv('LD_LIBRARY_PATH')]))
cc = sdk / 'bin/clang++-20'
flags = ['-nostdinc++', '-isystem', str(sdk / 'include/c++/14'),
         '-isystem', str(sdk / 'include/x86_64-linux-gnu/c++/14'),
         '-fno-rtti', '-femulated-tls', '-D__wyzar__', '-D_GLIBCXX_GTHREAD_USE_WEAK=0',
         '-ffunction-sections', '-fdata-sections', '-mno-red-zone',
         '-include', str(ROOT / 'user/browser/cxx_config.h')]
icu = output / 'icu/source'
if not (icu / 'common/unicode/uvernum.h').is_file():
    raise SystemExit('Run make webkit-jsc-icu first')
flags += ['-DU_STATIC_IMPLEMENTATION', '-DUCONFIG_NO_FILE_IO=1',
          '-I' + str(icu / 'common'), '-I' + str(icu / 'i18n')]
run('cmake', '-S', tree, '-B', build, '-DPORT=JSCOnly', '-DENABLE_STATIC_JSC=ON',
    '-DUSE_SYSTEM_MALLOC=ON', '-DENABLE_JIT=OFF', '-DENABLE_WEBASSEMBLY=OFF',
    '-DENABLE_C_LOOP=ON', '-DENABLE_SAMPLING_PROFILER=OFF', '-DUSE_HEADER_MAPS=OFF',
    '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_CXX_COMPILER=' + str(cc),
    '-DCMAKE_C_COMPILER=' + str(sdk / 'bin/clang-20'),
    '-DCMAKE_CXX_FLAGS=' + shlex.join(flags),
    '-DCMAKE_CXX_FLAGS_RELEASE=-Os -DNDEBUG',
    '-DRUBY_EXECUTABLE=' + (shutil.which(ruby) or ruby))
config = (build / 'cmakeconfig.h').read_text().splitlines()
for feature in ('ENABLE_JIT 0', 'ENABLE_C_LOOP 1', 'ENABLE_WEBASSEMBLY 0', 'USE_SYSTEM_MALLOC 1'):
    if '#define ' + feature not in config:
        raise SystemExit('Unexpected configuration for ' + feature)
# Despite its name, the second upstream object target owns shared
# bytecode, register and LLInt entry code even with ENABLE_JIT=0.
run('cmake', '--build', build, '-j', jobs, '--target', 'JavaScriptCore', 'JavaScriptCoreJIT')
extra = sorted((build / 'Source/JavaScriptCore/CMakeFiles/JavaScriptCoreJIT.dir').rglob('*.o'))
if not extra:
    raise SystemExit('Missing JavaScriptCore support objects')
run(cc, *flags, '-std=c++23', '-fPIC', '-c', ROOT / 'user/browser/jsc_once.cpp', '-o', output / 'once.o')
run('ld.lld', '-r', output / 'once.o', *extra, '-o', output / 'support.o')
print('Built JavaScriptCore interpreter archives in', output, flush=True)
