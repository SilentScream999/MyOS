"""Recreate Wyzar's static GL dispatch from an unpacked libepoxy 1.5.10."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

COMMANDS = {'glClear', 'glClearColor', 'glEnable', 'glDisable', 'glGetError',
            'glScissor', 'glViewport'}
DEST = Path(__file__).resolve().parents[1] / 'third_party/libepoxy'


def generate(root, temp):
    registry = ET.parse(root / 'registry/gl.xml')
    commands = registry.find('commands')
    for cmd in list(commands):
        if cmd.findtext('proto/name') not in COMMANDS:
            commands.remove(cmd)
    registry.find('extensions').clear()
    for feature in registry.findall('feature'):
        if feature.get('api') != 'gl':
            registry.getroot().remove(feature)
            continue
        for group in feature:
            for cmd in group.findall('command'):
                if cmd.get('name') not in COMMANDS:
                    group.remove(cmd)
    registry.write(temp / 'gl.xml')
    subprocess.run([sys.executable, root / 'src/gen_dispatch.py',
                    '--outputdir', temp, temp / 'gl.xml'], check=True)
    # Use global thunks with our static core resolver. The target has no
    # dlopen or process-wide failure hook. Retain abort on impossible names.
    code = (temp / 'gl_generated_dispatch.c').read_text()
    code = code.replace('#include "config.h"', '')
    code = code.replace('#include "dispatch_common.h"', '''#define PACKED __attribute__((packed))
#define ENDPACKED
#define USING_DISPATCH_TABLE 0
void *epoxy_get_core_proc_address(const char*, int);''')
    code = code.replace('#include "epoxy/gl.h"',
                        '#include "epoxy/gl.h"\n#include "dispatch_common.h"')
    start = code.index('    if (epoxy_resolver_failure_handler)')
    code = code[:start] + code[code.index('    abort();\n}', start):]
    common = (root / 'src/dispatch_common.h').read_text()
    common = (common[:common.index('#include "config.h"')] +
              common[common.index('#define GEN_GLOBAL'):common.index('#define glBegin_unwrapped')])
    return {'gl_generated_dispatch.c': code, 'dispatch_common.h': common,
            'include/epoxy/gl_generated.h': (temp / 'gl_generated.h').read_text()}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        for name, content in generate(args.source, Path(tmp)).items():
            target = DEST / name
            if args.check:
                if target.read_text() != content:
                    raise SystemExit(f'{target} differs from generated output')
            else:
                target.write_bytes(content.encode())
