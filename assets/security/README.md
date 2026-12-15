# Public CA trust data

`cacert.pem` is the unchanged Mozilla root CA extract published by curl, pinned
by `UPSTREAM.json`. It contains public certificates, not private keys or a copy
of the build host's trust store. Its MPL-2.0 license is distributed in
`assets/apps/https/data/mozilla-ca-license.txt` and in the HTTPS app package.

`tools/embed_tls_roots.py` verifies the checksum and count before generating the
ignored C header used by the app. To update, review the upstream source and
published checksum, replace the PEM and metadata together, then run the native
TLS/HTTPS tests. Browser-specific restrictions are not included in the PEM
extract; see [HTTPS](../../docs/HTTPS.md) for the implemented trust policy.
