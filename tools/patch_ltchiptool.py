"""Apply the reviewed ltchiptool 4.15.0 fixes in the current virtual environment."""
import hashlib
import os
from importlib.metadata import version
from pathlib import Path
import subprocess
import ltchiptool

ROOT = Path(__file__).resolve().parents[1]
os.environ.setdefault("PLATFORMIO_CORE_DIR", str(ROOT / ".build/platformio"))
# Hashes refer to complete, reviewed files after all four patches.
EXPECTED = {'ltchiptool/util/serialtool.py': 'bcb0621727b006c5b2a7d14320f46665e74111dd7546fbe654a76c38c3ee3518', 'ltchiptool/soc/ambz/util/ambztool.py': '4e2101ad4836ba2421a252d4794b4fc42b4cabc4b9b4a8ba962f4c482450bb24', 'ltchiptool/soc/ambz/binary.py': '892eaa94ad96fb83f5eef7385c569dbbb0402534c1e972177cb500d1aa9c4681'}

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def verify_patches():
    if version('ltchiptool') != '4.15.0':
        raise RuntimeError('Use the pinned ltchiptool 4.15.0 virtual environment')
    site = Path(ltchiptool.__file__).parent.parent
    for name, expected in EXPECTED.items():
        if digest(site / name) != expected:
            raise RuntimeError('Missing or changed patch: ' + name + '; run tools/patch_ltchiptool.py')
    return site

def main():
    if version('ltchiptool') != '4.15.0':
        raise RuntimeError('Refusing to patch a different ltchiptool version')
    site = Path(ltchiptool.__file__).parent.parent
    if all(digest(site / name) == expected for name, expected in EXPECTED.items()):
        print('All ltchiptool patches already verified'); return
    for name in ('read-timeout', 'rom-settle', 'rom-resync', 'initialized-ram-tail'):
        patch = ROOT / 'patches' / f'ltchiptool-4.15.0-{name}.patch'
        subprocess.run(['patch', '--batch', '--forward', '--fuzz=0', '-p1', '-i', str(patch)], cwd=site, check=True)
    verify_patches()
    print('All ltchiptool patches verified')

if __name__ == '__main__':
    main()
