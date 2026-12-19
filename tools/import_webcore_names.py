"""Import the parser's qualified names and DOM attributes from WPE 2.54.5."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

target = Path(__file__).resolve().parents[1] / 'third_party/webkit'
source = Path(sys.argv[1]).resolve()
if 'SET_PROJECT_VERSION(2 54 5)' not in (source / 'cmake/OptionsWPE.cmake').read_text():
    raise SystemExit('Expected WPE WebKit 2.54.5 Source directory')
core = source / 'WebCore'
derived = target / 'Derived'
families = [
    ('html/HTMLTagNames', 'html/HTMLAttributeNames'),
    ('svg/svgtags', 'svg/svgattrs'),
    ('mathml/mathtags', 'mathml/mathattrs'),
    (None, 'svg/xlinkattrs'), (None, 'xml/xmlattrs'), (None, 'xml/xmlnsattrs')
]
with tempfile.TemporaryDirectory() as tmp:
    def generate(*args):
        subprocess.run(['perl', core / 'dom/make_names.pl', *args], cwd=tmp, check=True)
    elements, attributes = [], []
    for tags, attrs in families:
        group = ['--elements', core / (tags + '.in')] if tags else []
        pair = ['--attrs', core / (attrs + '.in')]
        generate(*group, *pair)
        elements.extend(group)
        attributes.extend(pair)
    for enum in ('TagName', 'NodeName', 'Namespace'):
        generate('--enum', enum, *elements, *attributes)
    for file in Path(tmp).iterdir():
        if 'TypeHelpers' in file.name:
            continue
        shutil.copyfile(file, derived / file.name)
        if file.suffix == '.h':
            (derived / 'WebCore' / file.name).write_text(f'#include "../{file.name}"\n')

shutil.copyfile(source / 'WTF/wtf/EnumeratedArray.h', target / 'WTF/wtf/EnumeratedArray.h')
for path in ('layout/formattingContexts/FormattingConstraints.h',
             'layout/formattingContexts/inline/InlineFormattingConstraints.h',
             'dom/QualifiedName.h', 'dom/QualifiedName.cpp', 'dom/QualifiedNameCache.h',
             'dom/QualifiedNameCache.cpp', 'dom/Attribute.h', 'platform/CommonAtomStrings.h',
             'html/parser/HTMLNameCache.h', 'html/parser/HTMLNameCache.cpp', 'html/parser/AtomHTMLToken.h'):
    original = core / path
    local = target / 'WebCore' / path
    text = original.read_text()
    if path == 'dom/QualifiedName.cpp':
        # The restricted reader has no WebCore ThreadGlobalData or JS VM.
        text = text.replace('#include "ThreadGlobalData.h"', '').replace(
            'namespace WebCore {', '''namespace WebCore {
static QualifiedNameCache& readerNameCache()
{
    static thread_local QualifiedNameCache cache;
    return cache;
}''').replace('threadGlobalDataSingleton().qualifiedNameCache()', 'readerNameCache()')
    local.parent.mkdir(parents=True, exist_ok=True)
    local.write_text('\n'.join(line.rstrip() for line in text.splitlines()).rstrip() + '\n')
    if local.suffix == '.h':
        (derived / 'WebCore' / local.name).write_text(f'#include "WebCore/{path}"\n')
