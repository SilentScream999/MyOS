#!/usr/bin/env python3
"""Import an audited configured FFmpeg subset and extracted musl math objects.

Developer utility, not run by make. Inputs are pinned source trees and the
ld.lld --why-extract log from a freestanding player link. Normal builds are offline.
"""
import argparse
import re
import shutil
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
def copy(source,target):
    if target.is_file() and source.read_bytes()==target.read_bytes():return
    target.parent.mkdir(parents=True,exist_ok=True)
    shutil.copyfile(source,target)

def main():
    p=argparse.ArgumentParser();p.add_argument('work',type=Path);a=p.parse_args()
    ff=a.work/'ffmpeg-7.1.6';musl=a.work/'musl-1.2.5'
    out=ROOT/'third_party/ffmpeg';math=ROOT/'third_party/musl-math'
    sources=[];dependencies=set()
    for obj in sorted(ff.glob('libav*/*.o'))+sorted(ff.glob('libav*/*/*.o')):
        rel=obj.relative_to(ff)
        if rel.as_posix() in ('libavutil/log.o','libavutil/random_seed.o','libavutil/time.o'):continue
        dep=obj.with_suffix('.d')
        if not dep.exists():raise RuntimeError(f'Missing dependency file {dep}')
        names=dep.read_text().replace('\\\n',' ').split(':',1)[1].split()
        source=next((rel.with_suffix(ext) for ext in ('.c','.asm','.S') if (ff/rel.with_suffix(ext)).is_file()),None)
        if source is None:raise RuntimeError(f'Missing translation unit for {rel}')
        dependencies.update(names);sources.append(source.as_posix())
    for name in sorted(dependencies):
        src=(ff/name).resolve();rel=src.relative_to(ff.resolve())
        if not src.is_file():raise RuntimeError(f'Missing {src}')
        # The pinned decoder has a local slice dispatch hook. Preserve it
        # when refreshing generated files and the other upstream units.
        if rel.as_posix()=='libavcodec/h264dec.c' and (out/rel).exists():
            if 'wyz_picture(' in (out/rel).read_text():continue
        copy(src,out/rel)
    for name in ('COPYING.LGPLv2.1','LICENSE.md','RELEASE'):
        copy(ff/name,out/name)
    (out/'sources.mk').write_text('FFMPEG_SOURCES := '+' '.join('third_party/ffmpeg/'+s for s in sources)+'\n')
    objects=set(re.findall(r'math\.a\(([^)]+)\)',(a.work/'extract.tsv').read_text()))
    objects.update(n+'.o' for n in ('sqrtf','cosf','lrintf','lrint','llrint','copysign','llrintf'))
    math_sources=[]
    for obj in sorted(objects):
        name=Path(obj).stem;matches=[]
        for folder in ('src/math/x86_64','src/math','src/stdlib','src/time'):
            matches=[path for suffix in ('.c','.s','.S') if (path:=musl/folder/(name+suffix)).is_file()]
            if matches:break
        if len(matches)!=1:raise RuntimeError(f'Ambiguous math source {obj}: {matches}')
        rel=matches[0].relative_to(musl);copy(matches[0],math/rel);math_sources.append(rel.as_posix())
    for folder in ('include','arch/x86_64','arch/generic','src/internal','src/include','src/time','src/math','obj/include'):
        for src in (musl/folder).rglob('*.h'):copy(src,math/src.relative_to(musl))
    copy(musl/'COPYRIGHT',math/'COPYRIGHT')
    (math/'sources.mk').write_text('VIDEO_MATH_SOURCES := '+' '.join('third_party/musl-math/'+s for s in math_sources)+'\n')
    print(f'Imported {len(sources)} decoder translation units, {len(dependencies)} dependencies, {len(math_sources)} math/helpers')

if __name__=='__main__':main()
