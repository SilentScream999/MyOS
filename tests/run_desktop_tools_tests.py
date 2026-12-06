#!/usr/bin/env python3
"""Sanitizer tests for native search/ZIP state machines and malformed ZIP fixtures."""
from pathlib import Path
import io, struct, subprocess, tempfile, warnings, zipfile, zlib
from run_explorer_tests import save_png
from zip64_fixtures import fixtures as zip64_fixtures
ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'.storage-test'
def fixtures(folder):
    def make(entries, compression=zipfile.ZIP_DEFLATED):
        stream=io.BytesIO()
        with warnings.catch_warnings():
            warnings.simplefilter('ignore')
            with zipfile.ZipFile(stream,'w',compression=compression) as z:
                for name,data in entries:z.writestr(name,data)
        return stream.getvalue()
    def write(name,data):(folder/(name+'.zip')).write_bytes(data)
    good=io.BytesIO()
    with zipfile.ZipFile(good,'w') as z:
        z.writestr('hello.txt','Hello from a stored file.\n')
        z.writestr('nested/',b'',compress_type=zipfile.ZIP_DEFLATED)
        z.writestr('nested/notes.txt','N'*100000,compress_type=zipfile.ZIP_DEFLATED)
        z.writestr('empty/',b'')
        z.writestr('empty.txt',b'',compress_type=zipfile.ZIP_DEFLATED)
    write('good',good.getvalue());write('empty',make([]));write('program',make([('program.wiz','not an executable launch')]))
    write('implicit',make([('deep/inner/a.txt','A'),('deep/b.txt','B'),('deep-other/c.txt','C'),('root.txt','R'),('empty/',b'')]))
    valid=make([('notes.txt','some content')]);central=valid.index(b'PK\x01\x02');end=valid.index(b'PK\x05\x06')
    for name,path in [('traversal','../outside'),('absolute','/outside'),('backslash','a\\b'),('unicode','caf\u00e9.txt')]:write(name,make([(path,'x')]))
    for name,entries in [('duplicate',[('same','x'),('same','y')]),('conflict',[('a','x'),('a/b','y')])]:write(name,make(entries))
    link=zipfile.ZipInfo('link');link.create_system=3;link.external_attr=0o120777<<16;write('symlink',make([(link,'/outside')]))
    def patch(name,changes):
        data=bytearray(valid)
        for at,fmt,value in changes:struct.pack_into(fmt,data,at,value)
        write(name,data)
    patch('encrypted',[(central+8,'<H',1),(6,'<H',1)])
    patch('unsupported',[(central+10,'<H',99),(8,'<H',99)])
    patch('zip64',[(end+10,'<H',65535)])
    patch('split',[(end+4,'<H',1)])
    patch('too-many',[(end+8,'<H',4097),(end+10,'<H',4097)])
    patch('oversized',[(central+24,'<I',0x80000000)])
    patch('local-size',[(22,'<I',77)])
    patch('bad-end',[(end+12,'<I',1)])
    patch('nul',[(30,'<B',0),(central+46,'<B',0)])
    patch('local-name',[(30,'<B',ord('X'))])
    patch('bad-crc',[(14,'<I',0),(central+16,'<I',0)])
    data=bytearray(valid);data[30+len('notes.txt')]=0xff;write('bad-deflate',data)
    write('truncated',valid[:-8])
    class Unseekable(io.BytesIO):
        def seek(self,*args):raise io.UnsupportedOperation()
    stream=Unseekable()
    with zipfile.ZipFile(stream,'w',compression=zipfile.ZIP_DEFLATED) as z:z.writestr('descriptor.txt','streamed data')
    write('descriptor',stream.getvalue())
    # Much larger than the previous 8/16 MiB caps, while the production decoder
    # retains a 32 KiB dictionary and a 32 KiB input chunk.
    write('large-deflate',make([('large.bin',b'Z'*(32*1024*1024))]))
    write('large-stored',make([('large.bin',b'Y'*(20*1024*1024))],zipfile.ZIP_STORED))

def main():
    OUT.mkdir(exist_ok=True)
    flags=['clang++','-std=c++20','-O1','-g','-no-pie','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I.']
    subprocess.run(flags+['tests/file_totals_test.cpp','-o',str(OUT/'file-totals-test')],cwd=ROOT,check=True)
    subprocess.run([str(OUT/'file-totals-test')],cwd=ROOT,check=True)
    subprocess.run(flags+['tests/file_search_test.cpp','-o',str(OUT/'file-search-test')],cwd=ROOT,check=True)
    subprocess.run(flags+['tests/archive_manager_test.cpp','user/archive_inflate.cpp','-o',str(OUT/'archive-manager-test')],cwd=ROOT,check=True)
    subprocess.run(flags+['tests/zip_create_test.cpp','-o',str(OUT/'zip-create-test')],cwd=ROOT,check=True)
    subprocess.run(flags+['tests/extract_dialog_test.cpp','user/archive_inflate.cpp','-o',str(OUT/'extract-dialog-test')],cwd=ROOT,check=True)
    with tempfile.TemporaryDirectory(prefix='wyzar-zip-') as tmp:
        fixtures(Path(tmp));zip64_fixtures(Path(tmp))
        subprocess.run([str(OUT/'file-search-test'),str(OUT/'file-search-host.ppm')],cwd=ROOT,check=True)
        subprocess.run([str(OUT/'archive-manager-test'),tmp,str(OUT/'archive-manager-host.ppm')],cwd=ROOT,check=True)
        subprocess.run([str(OUT/'zip-create-test'),tmp],cwd=ROOT,check=True)
        subprocess.run([str(OUT/'extract-dialog-test'),tmp,str(OUT/'extract-dialog-host.ppm')],cwd=ROOT,check=True)
        with zipfile.ZipFile(Path(tmp)/'single.zip') as archive:
            assert archive.namelist()==['a.txt'] and archive.read('a.txt')==b'A'*100000
            assert archive.getinfo('a.txt').compress_size<2000
        for name in ('folder','overlap','multi'):
            with zipfile.ZipFile(Path(tmp)/(name+'.zip')) as archive:
                assert archive.testzip() is None
                assert archive.read('tree/nested/note.txt')==b'hello\n'
                assert archive.read('tree/.hidden')==b'hidden'
                assert archive.read('tree/zero')==b'' and archive.getinfo('tree/empty/').is_dir()
                if name=='multi':
                    assert archive.read('b.bin')==(Path(tmp)/'random.raw').read_bytes()
                    assert archive.read('a.txt')==b'A'*100000
        with zipfile.ZipFile(Path(tmp)/'cases.zip') as archive:
            assert archive.read('Case/item')==b'U' and archive.read('case/item')==b'L'
        with zipfile.ZipFile(Path(tmp)/'limit.zip') as archive:
            assert archive.read('limit.bin')==b'L'*(16*1024*1024)
            assert archive.getinfo('limit.bin').compress_type==zipfile.ZIP_DEFLATED
        with zipfile.ZipFile(Path(tmp)/'forced64.zip') as archive:
            assert archive.testzip() is None
            assert archive.read('a.txt')==b'A'*100000
            assert all(member.extract_version>=45 for member in archive.infolist())
        for name in ('full','streamed','local-only','local-streamed','no-signature','signature-crc','signature-crc-no-signature','empty'):
            with zipfile.ZipFile(Path(tmp)/('zip64-'+name+'.zip')) as archive:assert archive.testzip() is None
        for encoded in Path(tmp).glob('block-*.deflate'):
            assert zlib.decompress(encoded.read_bytes(),-15)==encoded.with_suffix('.raw').read_bytes(),encoded
        print('PASS: independent Python ZIP/CRC checks and zlib decoding of generated Deflate blocks')

    for name in ('file-search','archive-manager','extract-dialog'):save_png(OUT/(name+'-host.ppm'),OUT/(name+'-host.png'))
    for ppm in OUT.glob('archive-manager-host.ppm-*.ppm'):save_png(ppm,ppm.with_suffix('.png'))
if __name__=='__main__':main()
