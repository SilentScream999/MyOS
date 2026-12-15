#!/usr/bin/env python3
"""Import only pinned upstream runtime source/headers and licenses, never fixtures."""
import argparse
import hashlib
import json
import re
from pathlib import Path,PurePosixPath
import tarfile

SHA256='392215e5e4846df04e2f4c4516079303bd73edde837d8f3e68fb4d4d7ddf0126'
VERSION='mbedtls-4.1.2'
TREES=('include/','library/','tf-psa-crypto/include/','tf-psa-crypto/core/',
       'tf-psa-crypto/platform/','tf-psa-crypto/utilities/','tf-psa-crypto/extras/','tf-psa-crypto/dispatch/',
       'tf-psa-crypto/drivers/builtin/include/','tf-psa-crypto/drivers/builtin/src/')
LICENSES=('LICENSE','tf-psa-crypto/LICENSE')

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('archive',type=Path)
    args=parser.parse_args();assert hashlib.sha256(args.archive.read_bytes()).hexdigest()==SHA256,'Upstream checksum mismatch'
    destination=Path(__file__).resolve().parents[1]/'third_party/mbedtls';records={}
    with tarfile.open(args.archive,'r:bz2') as archive:
        for item in archive:
            if not item.isfile():continue
            path=PurePosixPath(item.name);assert '..' not in path.parts and not path.is_absolute()
            if path.parts[0]!=VERSION:continue
            name=PurePosixPath(*path.parts[1:]).as_posix()
            if name not in LICENSES and not (name.startswith(TREES) and path.suffix in ('.c','.h')):continue
            # No test/example subtrees, even if future archives put them under a runtime directory.
            if any(p in ('tests','test','programs','examples') for p in path.parts):continue
            data=archive.extractfile(item).read()
            assert not re.search(rb'-----BEGIN (?:RSA |EC |OPENSSH )?PRIVATE KEY-----\r?\n[A-Za-z0-9+/=]{32,}',data)
            target=destination/name;target.parent.mkdir(parents=True,exist_ok=True)
            if not target.exists() or target.read_bytes()!=data:target.write_bytes(data)
            records[name]=hashlib.sha256(data).hexdigest()
    assert len(records)>150
    (destination/'UPSTREAM.json').write_text(json.dumps({'version':'4.1.2','crypto_version':'1.1.2',
        'url':f'https://github.com/Mbed-TLS/mbedtls/releases/download/{VERSION}/{VERSION}.tar.bz2',
        'sha256':SHA256,'license_choice':'Apache-2.0','files':records},indent=2)+'\n')
    print(f'Imported {len(records)} unchanged runtime/license files; test keys and fixtures excluded.')

if __name__=='__main__':main()
