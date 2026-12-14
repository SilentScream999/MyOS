#!/usr/bin/env python3
from pathlib import Path
import subprocess
import tempfile
import struct
import zlib
import zipfile

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'.storage-test'

def save_png(ppm, output):
    magic, dimensions, maximum, data=Path(ppm).read_bytes().split(b'\n',3)
    assert magic==b'P6' and maximum==b'255'
    w,h=map(int,dimensions.split())
    def chunk(tag,value):
        return struct.pack('>I',len(value))+tag+value+struct.pack('>I',zlib.crc32(tag+value))
    raw=b''.join(b'\0'+data[y*w*3:(y+1)*w*3] for y in range(h))
    Path(output).write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+
                             chunk(b'IDAT',zlib.compress(raw))+chunk(b'IEND',b''))

def main():
    OUT.mkdir(exist_ok=True)
    exchange=OUT/'file-exchange-test'
    subprocess.run(['clang++','-std=c++20','-O1','-g','-no-pie','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I.','tests/file_exchange_test.cpp','-o',str(exchange)],cwd=ROOT,check=True)
    subprocess.run([str(exchange)],cwd=ROOT,check=True)
    binary=OUT/'explorer-test'
    subprocess.run(['clang++','-std=c++20','-O1','-g','-no-pie','-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer','-I.','tests/explorer_test.cpp','-o',str(binary)],cwd=ROOT,check=True)
    with tempfile.TemporaryDirectory(prefix='wyzar-explorer-') as tmp:
        subprocess.run([str(binary),tmp,str(OUT/'explorer-host.ppm')],cwd=ROOT,check=True)
    with zipfile.ZipFile(str(OUT/'explorer-host.ppm')+'.bulk.zip') as archive:
        assert len(archive.namelist())==598 and archive.testzip() is None
        assert all(archive.read(name)==b'P' for name in archive.namelist())
    save_png(OUT/'explorer-host.ppm',OUT/'explorer-host.png')
    for suffix in ('details-icons','icon-view','icon-view-small','view-menu','small-icons','medium-icons','large-icons','extra-large-icons'):
        save_png(str(OUT/'explorer-host.ppm')+'.'+suffix+'.ppm',OUT/('explorer-'+suffix+'.png'))
    save_png(str(OUT/'explorer-host.ppm')+'.enhancements.ppm',OUT/'explorer-enhancements-host.png')
    for ppm in OUT.glob('explorer-host.ppm.open-with*.ppm'):save_png(ppm,ppm.with_suffix('.png'))
    for ppm in OUT.glob('explorer-host.ppm.properties-*.ppm'):save_png(ppm,ppm.with_suffix('.png'))
    if (OUT/'explorer-host.ppm.pages.ppm').exists():save_png(OUT/'explorer-host.ppm.pages.ppm',OUT/'explorer-pages-host.png')

if __name__=='__main__':
    main()
