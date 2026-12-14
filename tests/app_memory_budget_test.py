#!/usr/bin/env python3
"""Budget loader-backed writable data across every bundled application."""
import json
import subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
# Includes data + BSS, so initialized maximum workspaces cannot evade the check.
BUDGETS={
    'settings':2,'image_viewer':1,'screenshot':1,'explorer':3,
    'notepad':1,'archive_manager':1,'extract':1,'doom':2,
    'video_player':24,'music_player':1,'file_search':1,'task_manager':1,
    'glass_test':1,'console':1,
}
def main():
    report={}
    for name,limit in BUDGETS.items():
        elf=ROOT/'build'/(name+'.elf')
        fields=subprocess.check_output(['size',str(elf)],text=True).splitlines()[1].split()
        data,bss=int(fields[1]),int(fields[2]);used=data+bss
        assert used<=limit*1024*1024,(name,'eager writable bytes',used,'budget MiB',limit)
        report[name]={'data_bytes':data,'bss_bytes':bss,'eager_mib':round(used/1048576,3)}
    for name in ('settings','image_viewer','screenshot','explorer','notepad','archive_manager','extract','doom'):
        manifest=(ROOT/'assets/apps'/name/'app.manifest').read_text().splitlines()
        abi=28 if name=='settings' else 26 if name=='screenshot' else 25
        assert f'abi={abi}' in manifest,(name,'must declare required desktop/allocation ABI')
    out=ROOT/'.storage-test/app-memory-audit.json';out.write_text(json.dumps(report,indent=2)+'\n')
    print('PASS: eager writable memory budgets for all bundled apps and console; ABI 25/26/28 manifests')
    print(json.dumps({name:value['eager_mib'] for name,value in report.items()},sort_keys=True))
if __name__=='__main__':main()
