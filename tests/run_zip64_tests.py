#!/usr/bin/env python3
"""Heavy boundary checks using sparse real files and independent Python ZIP IO."""
from pathlib import Path
import subprocess
import tempfile
import zipfile

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'.storage-test'

def main():
    OUT.mkdir(exist_ok=True)
    binary=OUT/'zip64-io-test'
    subprocess.run(['clang++','-std=c++20','-O2','-g','-no-pie','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I.',
                    'tests/zip64_io_test.cpp','user/archive_inflate.cpp','-o',str(binary)],cwd=ROOT,check=True)
    # Keep the sparse workload on Linux's local filesystem, where holes are
    # supported and teardown is bounded by allocated blocks, not logical size.
    with tempfile.TemporaryDirectory(prefix='wyzar-zip64-') as tmp:
        home=Path(tmp)/'home';home.mkdir();(home/'small.txt').write_bytes(b'offset ZIP64\n')
        with (home/'python-offset.zip').open('wb') as stream:
            stream.seek((1<<32)+4096)
            with zipfile.ZipFile(stream,'w') as archive:archive.writestr('python.txt',b'independent offset ZIP64\n')
        subprocess.run([str(binary),tmp],cwd=ROOT,check=True)
        for name in ('large','large-stored','native-offset','python-offset'):
            path=home/(name+'.zip')
            with zipfile.ZipFile(path) as archive:
                assert archive.testzip() is None
                entry=archive.infolist()[0]
                if name in ('large','large-stored'):assert entry.file_size==(1<<32)+65537 and entry.extract_version>=45
                if name=='large-stored':assert entry.compress_size==entry.file_size
                if name=='native-offset':assert entry.header_offset==(1<<32)+123 and archive.read(entry)==b'offset ZIP64\n'
                if name=='python-offset':assert entry.header_offset>(1<<32)
            assert path.stat().st_blocks*512<128*1024*1024
        print('PASS: Python independently verified ZIP64 metadata and streamed CRC for every byte beyond 4 GiB',flush=True)

if __name__=='__main__':main()
