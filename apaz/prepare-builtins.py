#!/usr/bin/env python3
# ApazPlayer PS5 - Cross-target compiler runtime for an ARM64 build host.
# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib
from pathlib import Path
import subprocess
import sys
import urllib.request

root = Path(__file__).resolve().parent.parent
cache = root / '.deps' / 'apaz-compiler-rt'
archive = cache / 'libclang-rt-18-dev_18.1.3-1_amd64.deb'
sha = '2e406b65eb8426b8988ca28bcf6db8568348c8e3fb3bda8c034104a2b4f32ba4'
url = 'https://archive.ubuntu.com/ubuntu/pool/universe/l/llvm-toolchain-18/' + archive.name
library = cache / 'root/usr/lib/llvm-18/lib/clang/18/lib/linux/libclang_rt.builtins-x86_64.a'
cache.mkdir(parents=True, exist_ok=True)
if not archive.exists() or hashlib.sha256(archive.read_bytes()).hexdigest() != sha:
    data = urllib.request.urlopen(url, timeout=90).read()
    if hashlib.sha256(data).hexdigest() != sha:
        sys.exit('LLVM compiler runtime checksum mismatch')
    archive.write_bytes(data)
if not library.is_file():
    # Extract to this project's cache; never install an AMD64 package on the host.
    subprocess.run(['dpkg-deb', '--extract', str(archive), str(cache / 'root')], check=True)
if not library.is_file():
    sys.exit('LLVM x86_64 compiler runtime missing from verified archive')
print(library)
