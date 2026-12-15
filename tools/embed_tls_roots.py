#!/usr/bin/env python3
"""Embed the checked-in public Mozilla CA extract, verifying pinned provenance."""
import hashlib
import json
from pathlib import Path
root=Path(__file__).resolve().parents[1]
source=root/'assets/security/cacert.pem';data=source.read_bytes()
metadata=json.loads((source.parent/'UPSTREAM.json').read_text())
assert hashlib.sha256(data).hexdigest()==metadata['sha256'],'CA extract checksum mismatch'
assert data.count(b'-----BEGIN CERTIFICATE-----')==metadata['certificates']
assert b'PRIVATE KEY' not in data
output=root/'build/tls/roots.h';output.parent.mkdir(parents=True,exist_ok=True)
text='// Generated from the pinned public CA extract. No host trust store is read.\nstatic const unsigned char tls_roots[] =\n'
text+=''.join('"'+''.join('\\%03o'%byte for byte in data[at:at+64])+'"\n' for at in range(0,len(data),64))+';\n'
if not output.exists() or output.read_text()!=text:output.write_text(text)
