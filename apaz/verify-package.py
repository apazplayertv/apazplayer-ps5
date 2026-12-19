#!/usr/bin/env python3
# ApazPlayer PS5 - Reject a mixed or incomplete application folder.
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import hashlib
import json
import sys

folder = Path(sys.argv[1])
expected_param = json.loads((Path(__file__).resolve().parent.parent / 'sce_sys/param.json').read_text())
param = json.loads((folder / 'sce_sys/param.json').read_text())
assert param['titleId'] == 'PPSA88127', 'Unexpected application identity'
assert param['contentVersion'] == expected_param['contentVersion'], 'Unexpected version'
assert all(v['titleName'] == 'ApazPlayer' for v in param['localizedParameters'].values() if isinstance(v, dict))
for name in ('eboot.bin', 'lapy.elf', 'sce_module/libc.prx', 'sce_sys/icon0.png'):
    assert (folder / name).stat().st_size > 0, f'Missing {name}'
manifest = json.loads((folder / 'lapy-manifest.json').read_text())
assert manifest['target_title'] == param['titleId'], 'Helper belongs to a different title'
assert hashlib.sha256((folder / 'lapy.elf').read_bytes()).hexdigest() == manifest['elf_sha256']
assert b'ApazPlayer' in (folder / 'eboot.bin').read_bytes(), 'Missing native ApazPlayer interface'
print('ApazPlayer PS5 package identity, files and helper checksum verified')
