#!/usr/bin/env python3
"""Refresh a standard WYZARBOOT volume without re-imaging the ext4 WYZARDATA.

Use only for kernel/boot-side builds compatible with the installed userland.
The complete pinned boot set is verified. A host-side backup is required.
No raw disks are opened, partition tables edited, or drive letters assigned.
"""
import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

PATHS = (
    'boot/wyzar', 'boot/initrd.tar', 'boot/init.elf',
    'limine.conf', 'EFI/BOOT/LIMINE.EFI', 'EFI/BOOT/BOOTX64.EFI',
)
PIN_MARKER = b'++CONFIG_B2SUM_SIGNATURE++'

def sha(data):
    return hashlib.sha256(data).hexdigest()

def pin(data):
    return hashlib.blake2b(data).hexdigest()

def file_set(directory):
    result = {}
    for name in PATHS:
        p = directory / name
        if not p.is_file() or p.is_symlink() or directory.resolve() not in p.resolve().parents:
            raise ValueError(f'Missing or unsafe boot file: {name}')
        if p.stat().st_size > 256 * 1024 * 1024:
            raise ValueError(f'Invalid boot file size: {name}')
        result[name] = p.read_bytes()
    return result

def verify(files):
    """Require stock standard single-entry config and matching content + pin."""
    lines = ['timeout: 0','editor_enabled: no','hash_mismatch_panic: yes',
             'quiet: yes','/WyzarOS','    protocol: limine']
    for name in PATHS[:3]:
        field = 'path' if name=='boot/wyzar' else 'module_path'
        lines.append(f'    {field}: boot():/{name}#{pin(files[name])}')
    if files['limine.conf'] != ('\n'.join(lines)+'\n').encode('ascii'):
        raise ValueError('Not a stock standard pinned boot set (signed/diagnostic images unsupported)')
    efi = files['EFI/BOOT/LIMINE.EFI']
    if efi.count(PIN_MARKER)!=1 or PIN_MARKER+pin(files['limine.conf']).encode('ascii') not in efi:
        raise ValueError('Limine loader does not enroll this configuration')
    if not files['EFI/BOOT/BOOTX64.EFI'].startswith(b'MZ') or not efi.startswith(b'MZ'):
        raise ValueError('Invalid EFI executables')
    if not files['boot/wyzar'].startswith(b'\x7fELF') or not files['boot/init.elf'].startswith(b'\x7fELF'):
        raise ValueError('Invalid kernel/init executables')

def atomic_file(path,data):
    """Only an existing verified directory is used; old or new file survives."""
    if not path.parent.is_dir() or path.parent.is_symlink():
        raise ValueError(f'Unsafe destination parent {path.parent}')
    temp=None
    try:
        with tempfile.NamedTemporaryFile(dir=path.parent,prefix='wyzupdate-',suffix='.tmp',delete=False) as f:
            temp=Path(f.name);f.write(data);f.flush();os.fsync(f.fileno())
        os.replace(temp,path);temp=None
        if path.read_bytes()!=data:
            raise IOError(f'Boot file readback mismatch: {path.name}')
        if os.name!='nt':
            fd=os.open(path.parent,os.O_RDONLY)
            try:os.fsync(fd)
            finally:os.close(fd)
    finally:
        if temp is not None:temp.unlink(missing_ok=True)

def save_set(directory,files):
    directory.mkdir(parents=False,exist_ok=False)
    for name,data in files.items():
        p=directory/name;p.parent.mkdir(parents=True,exist_ok=True)
        atomic_file(p,data)

def write_manifest(path,metadata):
    atomic_file(path,(json.dumps(metadata,indent=2)+'\n').encode())

def map_hashes(files):
    return {name:sha(data) for name,data in files.items()}

def stage(destination):
    from secure_boot import boot_files
    with tempfile.TemporaryDirectory(prefix='wyzar-boot-stage-') as tmp:
        files=boot_files(Path(tmp))
    verify(files)
    save_set(destination,files)
    write_manifest(destination/'manifest.json',{'version':1,'kind':'wyzar-boot-update','files':map_hashes(files)})
    print(f'Staged {sum(map(len,files.values())):,} bytes of coherent pinned boot files in {destination}')

def verify_bundle(bundle):
    meta=json.loads((bundle/'manifest.json').read_text())
    files=file_set(bundle);verify(files)
    if meta!={'version':1,'kind':'wyzar-boot-update','files':map_hashes(files)}:
        raise ValueError('Bundle inventory/checksum mismatch')
    return files

def target_volume(target,test_directory=False):
    """Physical execution explicitly uses a user-selected mounted USB FAT root.
    Test directories are a separate explicit mode, never mistaken for volumes.
    """
    if target.is_symlink() or not target.is_dir():
        raise ValueError('Target must be an existing directory/volume')
    target=target.resolve()
    if test_directory:
        if target==Path(target.anchor):
            raise ValueError('Test mode cannot target a volume root')
        return target
    if os.name!='nt' or not re.fullmatch(r'[A-Za-z]:\\',str(target)):
        raise ValueError('Specify the mounted WYZARBOOT drive root on Windows, e.g. E:\\')
    letter=target.drive[0].upper()
    # Drive-letter/USB identity is verified before any writes.
    result=subprocess.run(['powershell','-NoProfile','-NonInteractive','-Command',
        "$ErrorActionPreference='Stop'; $p=Get-Partition -DriveLetter "+letter+
        "; $d=Get-Disk -Number $p.DiskNumber; [pscustomobject]@{Bus=[string]$d.BusType;Boot=$d.IsBoot;System=$d.IsSystem}|ConvertTo-Json -Compress"],
        capture_output=True,text=True,check=True)
    disk=json.loads(result.stdout)
    if disk!={'Bus':'USB','Boot':False,'System':False}:
        raise ValueError('Target is not a non-system USB volume')
    label=ctypes.create_unicode_buffer(261);fs=ctypes.create_unicode_buffer(261)
    serial=ctypes.c_ulong();maxc=ctypes.c_ulong();flags=ctypes.c_ulong()
    if not ctypes.windll.kernel32.GetVolumeInformationW(str(target),label,len(label),
            ctypes.byref(serial),ctypes.byref(maxc),ctypes.byref(flags),fs,len(fs)):
        raise OSError('Cannot identify selected FAT volume')
    if label.value!='WYZARBOOT' or fs.value not in ('FAT','FAT32'):
        raise ValueError('Expected WYZARBOOT FAT partition; refusing any other volume')
    return target

def separate(local, target):
    local=local.resolve()
    if target==local or target in local.parents or local in target.parents:
        raise ValueError('Bundle and backup must be separate host paths, outside target')
    if os.name=='nt' and target.drive==local.drive:
        raise ValueError('Store bundle/backup on a different drive')
    return local

def plan(bundle,target,test=False):
    target=target_volume(target,test)
    bundle=separate(bundle,target)
    new=verify_bundle(bundle);old=file_set(target)
    verify(old)
    # Only the same known profile wrapper, not another firmware trust chain.
    if old[PATHS[-1]]!=new[PATHS[-1]]:
        raise ValueError('EFI profile wrapper changed; build/flash a complete image instead')
    if old['boot/initrd.tar']!=new['boot/initrd.tar'] or old['boot/init.elf']!=new['boot/init.elf']:
        raise ValueError('Userland changed; this boot-only updater cannot refresh WYZARDATA. Use the regular IMG or compatible individual .wiz installs.')
    changed=[n for n in PATHS if old[n]!=new[n]]
    amount=sum(len(new[n]) for n in changed)
    print(f'Would replace {len(changed)} of {len(PATHS)} boot files ({amount:,} bytes); WYZARDATA untouched.')
    for n in changed:print(f'  {n}: {len(new[n]):,} bytes')
    return target,old,new,changed

def restore(backup,target,test=False):
    target=target_volume(target,test)
    backup=separate(backup,target)
    info=json.loads((backup/'rollback.json').read_text())
    old=file_set(backup);verify(old)
    if info['version']!=1 or info['old']!=map_hashes(old) or set(info['new'])!=set(PATHS):
        raise ValueError('Invalid backup manifest')
    current=file_set(target)
    # Recover either complete or interrupted update. Do not overwrite a
    # later unrelated installed build.
    if any(sha(current[n]) not in (info['old'][n],info['new'][n]) for n in PATHS):
        raise ValueError('Target is no longer the backed-up boot set; refusing rollback')
    for n in PATHS:
        if current[n]!=old[n]:atomic_file(target/n,old[n])
    if map_hashes(file_set(target))!=info['old']:
        raise IOError('Rollback verification failed; keep backup')
    print('Restored and verified the complete original boot set.')

def apply(bundle,target,backup,test=False):
    target,old,new,changed=plan(bundle,target,test)
    backup=separate(backup,target)
    if not changed:return
    # Keep the originals on the host, and complete/fsync the rollback
    # inventory before altering a single byte on the mounted boot volume.
    save_set(backup,old)
    write_manifest(backup/'rollback.json',{'version':1,'old':map_hashes(old),'new':map_hashes(new)})
    if file_set(target)!=old:raise ValueError('Target changed during preparation')
    try:
        for n in changed:atomic_file(target/n,new[n])
        final=file_set(target);verify(final)
        if final!=new:raise IOError('Updated boot files do not match bundle')
    except BaseException:
        print(f'Update interrupted. Keep the media offline and restore from {backup} before booting.')
        raise
    print(f'Updated and verified the coherent boot set. Keep rollback at {backup}.')

def main():
    p=argparse.ArgumentParser(description=__doc__)
    sub=p.add_subparsers(dest='command',required=True)
    q=sub.add_parser('stage');q.add_argument('bundle',type=Path)
    for action in ('plan','apply','restore'):
        q=sub.add_parser(action)
        if action!='restore':q.add_argument('bundle',type=Path)
        q.add_argument('target',type=Path)
        if action!='plan':q.add_argument('backup',type=Path)
        q.add_argument('--test-directory',action='store_true',help='Disposable directory only, no real volume')
    a=p.parse_args()
    try:
        if a.command=='stage':stage(a.bundle)
        elif a.command=='plan':plan(a.bundle,a.target,a.test_directory)
        elif a.command=='apply':apply(a.bundle,a.target,a.backup,a.test_directory)
        else:restore(a.backup,a.target,a.test_directory)
    except (ValueError,OSError,subprocess.CalledProcessError,KeyError) as e:p.exit(1,f'Update refused: {e}\n')
if __name__=='__main__':main()
