"""Build only the Wyzar-specific objects for a static JSC C-loop executable."""
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys

out, sdk = [Path(arg).resolve() for arg in sys.argv[1:3]]
root = Path(__file__).resolve().parents[1]
port = root / 'user/browser/jsc'
dest = out / 'guest'
dest.mkdir(exist_ok=True)
os.chdir(dest)
os.environ['LD_LIBRARY_PATH'] = str(sdk/'lib/x86_64-linux-gnu') + ':' + os.getenv('LD_LIBRARY_PATH', '')
cc = sdk/'bin/clang-20'
cxx = sdk/'bin/clang++-20'

def run(*args, **kw):
    subprocess.run(args, check=True, **kw)

# Use the compiler's 128-bit integer builtins. Compile container and
# RTTI support from source without a host-specific FS stack canary.
flags = ['-DNDEBUG','-Os','-mno-red-zone','-fno-stack-protector','-fno-builtin','-ffunction-sections',
         '-fdata-sections','-fno-pie','-femulated-tls','-I',root,'-I',root/'third_party/musl']
abi = root/'third_party/jsc-abi'
abi_sources = sorted(abi.glob('*.cc')) + sorted((abi/'cxx11').glob('*.cc'))
for source in abi_sources:
    run(cxx, *flags, '-std=c++11', '-fno-exceptions', '-c', source, '-o', source.stem+'.o')
c_sources = sorted(port.glob('*.c')) + sorted((root/'third_party/musl/jsc').glob('*.c'))
for source in c_sources:
    run(cc, *flags, '-ffp-contract=off', '-Wno-shift-op-parentheses', '-Dhidden=', '-c', source, '-o', source.stem+'.o')
run(cxx, *flags, '-std=c++20','-fno-exceptions','-fno-rtti','-c',port/'numbers.cpp','-o','numbers.o')

# Keep English and root locale data, shared Unicode tables and fallbacks.
# Replace the data symbol before libicu-jsc.a is searched.
data = out/'icu/source/data/in/icudt77l.dat'
packed = dest/data.name
if not packed.exists() or packed.stat().st_mtime < max(data.stat().st_mtime,Path(__file__).stat().st_mtime):
    names = subprocess.check_output(['icupkg','-l',data],text=True).splitlines()
    remove = [n for n in names if n.endswith(('.cnv','.dict','.spp')) or
              (n.endswith('.res') and not re.fullmatch(r'(root|en|en_US|en_001)\.res',Path(n).name)
               and re.match(r'^[a-z]{2,3}(_|\.)',Path(n).name))]
    Path('remove.txt').write_text('\n'.join(remove)+'\n')
    run('icupkg','--ignore-deps','-r','remove.txt',data,packed)
run(cc, '-c','-x','assembler','-','-o','data.o',text=True,input="""
.section .rodata
.balign 16
.globl icudt77_dat
icudt77_dat:
.incbin "icudt77l.dat"
.section .note.GNU-stack,"",@progbits
""")

wtf = out/'wpe/Source/WTF/wtf'
opts = (out/'build/Source/WTF/wtf/CMakeFiles/WTF.dir/flags.make').read_text()
wtf_flags = [arg for line in opts.splitlines() if line.startswith('CXX_')
             for arg in shlex.split(line.split(' = ',1)[1])]

def replace_span(text, start, end, replacement):
    a = text.index(start)
    b = text.index(end,a)
    return text[:a] + replacement + '\n' + text[b:]

def compile_wtf(source, text):
    path = Path(source.name)
    path.write_text(text)
    run(cxx,*wtf_flags,'-I',root,'-I',source.parent,'-Os','-Wno-unused-function','-c',path,'-o',path.stem+'.o')

# The small reader uses private TLS. Full JSC needs the VM-selected atom table.
source = root/'third_party/webkit/WTF/wtf/text/AtomStringImpl.cpp'
compile_wtf(source, '#define WYZAR_JSC_ATOM_TABLE 1\n' + source.read_text())

source = wtf/'posix/ThreadingPOSIX.cpp'
text = replace_span(source.read_text(), '#if !OS(DARWIN)\nclass Semaphore', '#if OS(LINUX)\nThreadIdentifier',
                    'void Thread::initializePlatformThreading() { }')
text = text.replace('#include "config.h"', '#include "config.h"\n#include "user/browser/worker_stack.h"')
text = replace_span(text,'void Thread::initializeCurrentThreadEvenIfNonWTFCreated()', 'static void* wtfThreadEntryPoint',
                    'void Thread::initializeCurrentThreadEvenIfNonWTFCreated() { }')
text = replace_span(text,'bool Thread::signal(int signalNumber)', '#if OS(DARWIN)\nstruct ThreadStateMetadata',
                    (port/'cooperative.inc').read_text())
# The initial task can run before UTC has been confirmed. Convert the
# remaining interval to a monotonic deadline even in that case.
text = replace_span(text, '    double rawSeconds = absoluteTime.', '    time_t timeSeconds',
                    '''    double rawSeconds = MonotonicTime::now().secondsSinceEpoch().value()
        + (absoluteTime - WallTime::now()).value();
    if (rawSeconds <= 0)
        return false;''')
text = text.replace('pthread_cond_timedwait(&m_condition, &mutex.impl(), &targetTime)',
                    'pthread_cond_clockwait(&m_condition, &mutex.impl(), CLOCK_MONOTONIC, &targetTime)')
compile_wtf(source,text)

source = wtf/'CurrentTime.cpp'
text = source.read_text().replace('#elif OS(LINUX)', '#elif OS(WYZAR) || OS(LINUX)')
text = text.replace('CLOCK_MONOTONIC_COARSE', 'CLOCK_MONOTONIC').replace('CLOCK_BOOTTIME', 'CLOCK_MONOTONIC')
compile_wtf(source,text)
# No signal handlers are supported. Fail if an engine configuration tries
# to install one (for example, a JIT requiring fault handling).
source = wtf/'threads/Signals.cpp'
text = replace_span(source.read_text(),'    if (!handlers.useMach) {\n        for (unsigned i = 0; i < numberOfSignals;', '\n}\n\n} // namespace WTF',
                    '    for (unsigned i = 0; i < numberOfSignals; ++i)\n        RELEASE_ASSERT(!handlers.numberOfHandlers[i]);')
compile_wtf(source,text)

# The watchdog gets a conservative elapsed-time budget. This clock also
# charges time spent descheduled. Do not advertise a POSIX thread CPU clock.
source = wtf/'posix/CPUTimePOSIX.cpp'
text = source.read_text().replace('clock_gettime(CLOCK_THREAD_CPUTIME_ID,', 'clock_gettime(CLOCK_MONOTONIC,')
# Wyzar has no getrusage counters. Preserve the distinction between a
# missing process CPU sample and a measurement of zero.
text = replace_span(text, '    struct rusage resource', '\n}\n\nSeconds CPUTime::forCurrentThread()',
                    '    return std::nullopt;')
compile_wtf(source,text)

# Use an explicit list so unrelated files from a previous build stay out.
objects = [source.stem+'.o' for source in c_sources + abi_sources]
objects += ['numbers.o','data.o','AtomStringImpl.o','ThreadingPOSIX.o','Signals.o','CurrentTime.o','CPUTimePOSIX.o']
run('ld.lld','-r',*objects,'-o','port.o')

print('Prepared native interpreter support and compact ICU data in', dest)
