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
    run(ruby, '--disable-gems', wtf / 'GeneratePreferences.rb', '--frontend', 'JavaScriptCore',
        '--outputDir', jsc, '--template', js / 'Scripts/PreferencesTemplates/JSCWebPreferenceOptions.h.erb',
        wtf / 'Preferences/UnifiedWebPreferences.yaml')
    (stage / 'CSSValueKeywords.in').write_bytes((css / 'CSSValueKeywords.in').read_bytes()
                                               + (css / 'SVGCSSValueKeywords.in').read_bytes())
    run(sys.executable, css / 'scripts/process-css-values.py', '--defines', '', '--gperf-executable', 'gperf')
    return ('HTMLEntityTable.cpp', 'UnicodePatternTables.h', 'LexerUnicodePropertyTables.h',
            'KeywordLookup.h', 'Lexer.lut.h', 'JavaScriptCore/JSCBuiltins.h',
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
