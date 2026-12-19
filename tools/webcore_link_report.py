"""Show the symbols still required when the guest retains full engine entry points."""
from pathlib import Path
import subprocess
import sys
import tempfile

out = Path(sys.argv[1])
link = sys.argv[2:]
# The guest is x86-64 using Clang's Itanium C++ ABI. Resolve the actual
# signatures from these objects. A renamed or missing entry point is an
# audit failure, since ld.lld may silently ignore an unmatched -u option.
roots = [
    ('browser_webcore_document', 'wyzar_render_document'),
    ('HTMLDocument', '_ZN7WebCore12HTMLDocumentC1E'),
    ('Document', '_ZN7WebCore8Document12updateLayoutE'),
    ('WebProcess', '_ZN6WebKit10WebProcess20initializeWebProcessE'),
    ('WebPage', '_ZN6WebKit7WebPage11loadRequestE'),
]
failed = False
services = bool(link and link[0] == '--services')
if services:
    link.pop(0)
    roots = [
        ('WebProcessPool', '_ZN6WebKit14WebProcessPoolC1'),
        ('NetworkProcess', '_ZN6WebKit14NetworkProcessC1'),
        ('NetworkConnectionToWebProcess', '_ZN6WebKit29NetworkConnectionToWebProcessC1'),
        ('SWServer', '_ZN7WebCore8SWServerC1'),
        ('WebSWServerConnection', '_ZN6WebKit21WebSWServerConnectionC1'),
        ('WebProcessPool.createWebPage', '_ZN6WebKit14WebProcessPool13createWebPageE'),
        ('NetworkProcess.initialize', '_ZN6WebKit14NetworkProcess24initializeNetworkProcessE'),
        ('SWServer.scheduleJob', '_ZN7WebCore8SWServer11scheduleJobE'),
        ('WebSWServerConnection.matchRegistration', '_ZN6WebKit21WebSWServerConnection17matchRegistrationE'),
    ]
with tempfile.TemporaryDirectory(dir=out) as tmp:
    for unit, prefix in roots:
        obj = out / 'obj' / (unit.partition('.')[0] + '.o')
        symbols = subprocess.check_output(['nm', '-g', '--defined-only', obj], text=True)
        matches = [line.split()[-1] for line in symbols.splitlines() if line.split()[-1].startswith(prefix)]
        if len(matches) != 1:
            raise SystemExit(f'Expected a unique entry point in {obj}, found {matches}')
        # Do not pull the renderer probe's startup and cookie dependencies
        # into a standalone service. Retain exactly the audited entry.
        args = [*link, '-e', matches[0]] if services else link
        if unit.startswith(('Network', 'SWServer', 'WebSW')):
            # Resolve the full Soup helpers before the reduced archive
            # can supply its case-insensitive string helpers.
            args.insert(1, str(out / 'service-soup/soup-misc.o'))
            args = ['@' + str(out / 'network.rsp') if arg == '@' + str(out / 'objects.rsp') else arg for arg in args]
        result = subprocess.run([*args, '-u', matches[0], '-o', Path(tmp) / 'trial.elf'],
                                stderr=subprocess.PIPE, text=True)
        missing = set()
        for line in result.stderr.splitlines():
            if 'error: undefined symbol: ' in line:
                missing.add(line.split('error: undefined symbol: ', 1)[1])
            elif 'error:' in line:
                raise SystemExit(line)
        if result.returncode and (not missing or result.returncode != 1):
            raise SystemExit(result.stderr or 'Unexpected linker failure')
        failed |= bool(missing)
        report = out / (unit + '.missing')
        report.write_text(''.join(name + '\n' for name in sorted(missing)))
        print(f'{unit}: {len(missing)} unresolved symbols ({report})')
if failed:
    raise SystemExit('Unresolved WebCore or WebKit entry point dependencies')
