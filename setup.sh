#!/bin/sh
set -eu
cd "$(dirname "$0")"

if [ ! -f /etc/os-release ]; then
    echo "Setup requires Ubuntu 22.04 x86-64 (native Linux or WSL)." >&2
    exit 1
fi
. /etc/os-release
if [ "$ID" != ubuntu ] || [ "$VERSION_ID" != 22.04 ] || [ "$(uname -m)" != x86_64 ]; then
    echo "Setup currently supports Ubuntu 22.04 x86-64 (native Linux or WSL)." >&2
    exit 1
fi
if ! command -v python3 >/dev/null 2>&1; then
    for argument in "$@"; do
        if [ "$argument" = --check ]; then
            echo "Missing prerequisite: python3" >&2
            exit 1
        fi
    done
    as_root() {
        if [ "$(id -u)" = 0 ]; then "$@"; else sudo "$@"; fi
    }
    as_root apt-get update
    as_root apt-get install -y --no-install-recommends python3
fi
exec python3 tools/setup_build.py --install-host-deps "$@"
