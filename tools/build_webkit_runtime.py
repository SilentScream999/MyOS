"""Compile native runtime objects from a local WPE WebKit release.

Use the SDK and target flags supplied by make. Keep generated headers, Ruby
inputs and the full source checkout out of the browser image. The extractor
objects contain target constants and are read as data, never executed.
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
UNITS = """
JavaScriptCore/runtime/VM JavaScriptCore/runtime/JSGlobalObject
JavaScriptCore/runtime/Completion JavaScriptCore/heap/Heap
JavaScriptCore/parser/Parser JavaScriptCore/interpreter/Interpreter
JavaScriptCore/llint/LLIntCLoop JavaScriptCore/llint/LLIntData
JavaScriptCore/llint/LLIntSlowPaths JavaScriptCore/llint/LowLevelInterpreter
JavaScriptCore/API/JSBase JavaScriptCore/API/JSContextRef
JavaScriptCore/API/JSObjectRef JavaScriptCore/API/JSStringRef
JavaScriptCore/API/JSValueRef JavaScriptCore/API/JSClassRef
JavaScriptCore/API/OpaqueJSString JavaScriptCore/runtime/JSLock
JavaScriptCore/runtime/SmallStrings JavaScriptCore/runtime/VMEntryScope
JavaScriptCore/llint/LLIntThunks JavaScriptCore/llint/LLIntExceptions
JavaScriptCore/llint/LLIntEntrypoint JavaScriptCore/interpreter/CLoopStack
JavaScriptCore/interpreter/MicrotaskCall JavaScriptCore/runtime/MicrotaskQueue
JavaScriptCore/runtime/JSMicrotask JavaScriptCore/runtime/JSMicrotaskDispatcher
WebCore/dom/EventLoop
""".split()


def build(source, ruby, workers, compiler, flags, work):
    js = source / 'JavaScriptCore'
    gen = work / 'generated'
    gen.mkdir()
    out = ROOT / 'build/browser/jsc'
    out.mkdir(parents=True, exist_ok=True)

    def run(*args, **options):
        subprocess.run(args, check=True, cwd=work, **options)

    # Keep repeated include lookups on the Linux filesystem under WSL.
    paths = ['third_party/webkit', 'third_party/icu/source/common/unicode', 'user/browser/cxx_config.h']
    archive = subprocess.check_output(['tar', 'cf', '-', *paths], cwd=ROOT)
    run('tar', 'xf', '-', input=archive)
    # One canonical header per path. Mixing the SDK subset and the original
    # header by two physical paths defeats pragma once in quoted includes.
    overlay = work / 'third_party/webkit'
    headers = work / 'include'
    includes = ['-Igenerated', '-Iinclude', '-Iinclude/JavaScriptCore', '-Iinclude/WebCore',
                f'-I{overlay}/JavaScriptCore', f'-I{overlay}/WebCore',
                f'-I{source}', f'-I{source}/WTF', f'-I{source}/bmalloc']
    for module in ('JavaScriptCore', 'WebCore'):
        folder = headers / module
        folder.mkdir(parents=True)
        for header in sorted((source / module).rglob('*.h')):
            if {'win', 'cocoa', 'ios', 'gtk', 'mac', 'android', 'tests', 'test'} & set(header.relative_to(source).parts):
                continue
            local = overlay / header.relative_to(source)
            if not local.exists():
                local.parent.mkdir(parents=True, exist_ok=True)
                local.symlink_to(header)
            alias = folder / header.name
            if not alias.exists():
                alias.symlink_to(local)

    def compile_unit(unit):
        obj = work / (Path(unit).name + '.o')
        print('Compiling', unit, flush=True)
        # Large generated interpreter functions are expensive to optimize.
        translation = overlay / (unit + '.cpp')
        if not translation.exists():
            translation.symlink_to(source / (unit + '.cpp'))
        run(compiler, *flags, '-O0', '-DRELEASE_WITHOUT_OPTIMIZATIONS', *includes, '-c', translation, '-o', obj)
        return obj

    run(ruby, '--disable-gems', js / 'generator/main.rb', js / 'bytecode/BytecodeList.rb',
        '--bytecode_structs_h', gen / 'BytecodeStructs.h', '--init_bytecodes_asm', gen / 'InitBytecodes.asm',
        '--bytecodes_h', gen / 'Bytecodes.h', '--bytecode_indices_h', gen / 'BytecodeIndices.h',
        '--wasm_json', js / 'wasm/wasm.json', '--bytecode_dumper', gen / 'BytecodeDumperGenerated.cpp')
    if (gen / 'Bytecodes.h').read_bytes() != (work / 'third_party/webkit/Derived/JavaScriptCore/Bytecodes.h').read_bytes():
        raise SystemExit('Bytecode definition mismatch')
    run(sys.executable, js / 'wasm/generateWasmOpsHeader.py', js / 'wasm/wasm.json', gen / 'WasmOps.h')
    with (gen / 'JSGlobalObject.lut.h').open('wb') as stream:
        run('perl', js / 'create_hash_table', js / 'runtime/JSGlobalObject.cpp', stdout=stream)

    def assemble(script, *args):
        run(ruby, '--disable-gems', js / 'offlineasm' / script, f'-I{gen}/',
            js / 'llint/LowLevelInterpreter.asm', *args,
            env={**os.environ, 'CMAKE_CXX_COMPILER_ID': 'Clang', 'GCC_OFFLINEASM_SOURCE_MAP': '0'})

    assemble('generate_settings_extractor.rb', gen / 'LLIntDesiredSettings.h', 'C_LOOP')
    settings = compile_unit('JavaScriptCore/llint/LLIntSettingsExtractor')
    assemble('generate_offset_extractor.rb', settings, gen / 'LLIntDesiredOffsets.h', 'C_LOOP', 'normal')
    offsets = compile_unit('JavaScriptCore/llint/LLIntOffsetsExtractor')
    assemble('asm.rb', offsets, gen / 'LLIntAssembly.h', 'normal')

    with ThreadPoolExecutor(max_workers=workers) as pool:
        objects = list(pool.map(compile_unit, UNITS))
    combined = work / 'runtime.o'
    run('ld.lld', '-r', *objects, '-o', combined)
    symbols = subprocess.check_output(['nm', '-C', '--defined-only', combined], text=True)
    for entry in ('JSEvaluateScript', 'JSGlobalContextCreate', 'vmEntryToJavaScript',
                  'JSC::LLInt::CLoop::execute(', 'WebCore::EventLoop::run('):
        if ' T ' + entry not in symbols:
            raise SystemExit(f'Missing entry point: {entry}')
    missing = subprocess.check_output(['nm', '-uC', combined], text=True)
    (out / 'unresolved.txt').write_text(missing)
    shutil.copyfile(combined, out / 'runtime.o')
    print(f'Compiled {len(objects)} objects. {len(missing.splitlines())} external symbols before final linking.')


if __name__ == '__main__':
    path, ruby, jobs, cc, *flags = sys.argv[1:]
    source = Path(path).resolve()
    version = source / 'cmake/OptionsWPE.cmake'
    if not version.is_file() or 'SET_PROJECT_VERSION(2 54 5)' not in version.read_text():
        raise SystemExit('Set WK_SOURCE to the Source directory of WPE WebKit 2.54.5')
    with tempfile.TemporaryDirectory(prefix='wyzar-runtime-') as directory:
        build(source, ruby, int(jobs), cc, flags, Path(directory))
