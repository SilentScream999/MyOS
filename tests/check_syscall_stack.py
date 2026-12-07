#!/usr/bin/env python3
"""Compile isolated kernel stack reports with the actual Makefile flags."""
from pathlib import Path
import shlex
import subprocess

ROOT=Path(__file__).resolve().parents[1]
def main():
    output=ROOT/'.storage-test/syscall-stack-check.o';output.parent.mkdir(exist_ok=True)
    dry=subprocess.check_output(['make','-n','-B','src/kernel.o'],cwd=ROOT,text=True)
    command=shlex.split(next(line for line in dry.splitlines() if line.startswith('clang') and line.endswith('-o src/kernel.o')))
    command[command.index('-o')+1]=str(output);command+=['-fstack-usage']
    subprocess.run(command,cwd=ROOT,check=True,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
    frames={}
    for line in output.with_suffix('.su').read_text().splitlines():
        location,size,kind=line.split('\t');frames[location]=int(size)
    for name in ('syscall_dispatch_body','sys_dispatch_file_operation'):
        found=[size for location,size in frames.items() if name in location]
        assert len(found)==1,(name,found)
        assert found[0]<=1024,(name,found[0],'exceeds 1024-byte entry/publication budget')
        print(f'PASS: {name} uses {found[0]} stack bytes (limit 1024)')
if __name__=='__main__':main()
