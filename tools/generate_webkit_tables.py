"""Regenerate the browser tables from an unpacked WPE WebKit 2.54.5 Source directory."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1] / 'third_party/webkit'


def generate(source, stage, ruby):
    js = source / 'JavaScriptCore'
    css = source / 'WebCore/css'
    parser = source / 'WebCore/html/parser'
    wtf = source / 'WTF/Scripts'
    jsc = stage / 'JavaScriptCore'
    jsc.mkdir()

    def run(*args, output=None):
        if output:
            with (stage / output).open('wb') as stream:
                subprocess.run(args, cwd=stage, stdout=stream, check=True)
        else:
            subprocess.run(args, cwd=stage, check=True)

    run(sys.executable, parser / 'create-html-entity-table', '-o', 'HTMLEntityTable.cpp',
        parser / 'HTMLEntityNames.in')
    run(sys.executable, js / 'yarr/generateYarrUnicodePropertyTables.py',
        js / 'ucd', 'UnicodePatternTables.h')
    run(sys.executable, js / 'parser/generateLexerUnicodePropertyTables.py',
        js / 'ucd/UnicodeData.txt', 'LexerUnicodePropertyTables.h')
    run(sys.executable, js / 'KeywordLookupGenerator.py', js / 'parser/Keywords.table',
        output='KeywordLookup.h')
    run('perl', js / 'create_hash_table', js / 'parser/Keywords.table', output='Lexer.lut.h')
    run(sys.executable, js / 'Scripts/generate-js-builtins.py', '--framework', 'JavaScriptCore',
        '--output-directory', jsc, '--combined', *sorted((js / 'builtins').glob('*.js')),
        js / 'inspector/InjectedScriptSource.js')
    run(ruby, '--disable-gems', js / 'generator/main.rb', js / 'bytecode/BytecodeList.rb',
        '--bytecode_structs_h', 'BytecodeStructs.h', '--init_bytecodes_asm', 'InitBytecodes.asm',
        '--bytecodes_h', jsc / 'Bytecodes.h', '--bytecode_indices_h', 'BytecodeIndices.h',
        '--wasm_json', js / 'wasm/wasm.json', '--bytecode_dumper', 'BytecodeDumperGenerated.cpp')
    run(ruby, '--disable-gems', wtf / 'GeneratePreferences.rb', '--frontend', 'JavaScriptCore',
        '--outputDir', jsc, '--template', js / 'Scripts/PreferencesTemplates/JSCWebPreferenceOptions.h.erb',
        wtf / 'Preferences/UnifiedWebPreferences.yaml')
    (stage / 'CSSValueKeywords.in').write_bytes((css / 'CSSValueKeywords.in').read_bytes()
                                               + (css / 'SVGCSSValueKeywords.in').read_bytes())
    run(sys.executable, css / 'scripts/process-css-values.py', '--defines', '', '--gperf-executable', 'gperf')
    run(sys.executable, css / 'scripts/process-css-properties.py', '--properties',
        css / 'CSSProperties.json', '--defines', '', '--gperf-executable', 'gperf')
    # Keep upstream property IDs and the lookup table. Serialization and
    # Settings-based exposure tests depend on the full WebCore style engine.
    header = stage / 'CSSPropertyNames.h'
    body = stage / 'CSSPropertyNames.cpp'
    h, cpp = header.read_text(), body.read_text()
    header.write_text(h[:h.index('constexpr auto firstTopPriorityProperty')] +
                      'CSSPropertyID findCSSProperty(const char*, unsigned);\n}\n')
    body.write_text(cpp[:cpp.index('#include "BoxSides.h"')] +
                    '#include <string.h>\nnamespace WebCore {\n' +
                    cpp[cpp.index('struct CSSPropertyHashTableEntry {'):cpp.index('ASCIILiteral nameLiteral(')] +
                    '}\n')
    return ('CSSPropertyNames.h', 'CSSPropertyNames.cpp', 'HTMLEntityTable.cpp', 'UnicodePatternTables.h', 'LexerUnicodePropertyTables.h',
            'KeywordLookup.h', 'Lexer.lut.h', 'JavaScriptCore/JSCBuiltins.h', 'JavaScriptCore/Bytecodes.h',
            'JavaScriptCore/JSCWebPreferenceOptions.h', 'CSSValueKeywords.h', 'CSSValueKeywords.cpp')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('--ruby', default='ruby')
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        stage = Path(tmp)
        for name in generate(args.source.resolve(), stage, args.ruby):
            dest = ROOT / 'Derived' / name
            data = (stage / name).read_bytes()
            if args.check:
                if dest.read_bytes() != data:
                    raise SystemExit(f'Generated file differs at {dest}')
            else:
                dest.write_bytes(data)


if __name__ == '__main__':
    main()
