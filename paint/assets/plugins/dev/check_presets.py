# Checks the preset metadata of every .arm in a folder: python check_presets.py <folder>
import json
import pathlib
import struct
import sys

KEY = b'\xdb' + struct.pack('<I', len(b'preset_meta')) + b'preset_meta'
TARGETS = {'generator': 'mask', 'material': 'layer'}  # By first tag
COUNT = 7


def check(path):
    data = path.read_bytes()
    i = data.rfind(KEY)
    if i < 0:
        return 'no preset_meta'
    i += len(KEY)
    if data[i] != 0xdb:
        return 'preset_meta is not a string'
    size = struct.unpack_from('<I', data, i + 1)[0]
    end = i + 5 + size
    if not end <= len(data) <= end + 1:
        return 'preset_meta is not the last key'
    meta = json.loads(data[i + 5:end])
    tags = meta['tags'].split(',')
    if tags[0] not in TARGETS or tags.count('generator') != (tags[0] == 'generator'):
        return f"tags are {meta['tags']!r}"
    want = {'kind': 'material', 'target': TARGETS[tags[0]], 'uses_bake_nodes': False, 'layer_ref_count': 0}
    for key, value in want.items():
        if meta.get(key) != value:
            return f'{key} is {meta.get(key)!r}, not {value!r}'
    print(f"  ok   {path.name}: {meta['tags']}")
    return None


files = sorted(pathlib.Path(sys.argv[1]).glob('*.arm'))
errors = [(f.name, e) for f in files if (e := check(f))]
for name, error in errors:
    print(f'  FAIL {name}: {error}')
if len(files) != COUNT:
    print(f'  FAIL {len(files)} .arm files, not {COUNT}')
sys.exit(1 if errors or len(files) != COUNT else 0)
