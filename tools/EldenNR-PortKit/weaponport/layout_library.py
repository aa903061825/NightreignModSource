"""Vertex-layout signatures of every NR weapon FLVER (cache/weaponport/nr-weapon-layouts.json).

models.ps1 converts each ER mesh to an NR SFX layout from a hash-locked native template. A source mesh with more
streams than the default template mesh (2 vertex colors, 3 UVs; melee-b  wp_a_0306/0462) needs a real NR mesh
that owns that layout. Built once: the NR weapon parts are extracted to a scratch dir, scanned and removed again.
    py -3 layout_library.py
"""
from __future__ import annotations

import json
import shutil
import subprocess


from core import CACHE, load
from sources import EXTRACT, GAMES, key_file, keys

OUT = CACHE / 'nr-weapon-layouts.json'
HERE = __import__('pathlib').Path(__file__).resolve().parent



def build():
    root, _, _, archives = GAMES['nr']
    keys('nr')
    scratch = CACHE / 'nr-layout-scan'
    # every wp_a_NNNN name (the extractor stops at the first absent path, so list the present ones per archive)
    scratch.mkdir(parents=True, exist_ok=True)
    names = scratch / 'names.txt'
    names.write_text('\n'.join(f'/parts/wp_a_{i:04d}.partsbnd.dcx' for i in range(10000)), 'utf-8')
    for a in archives:
        if a.startswith('sd'):
            continue
        listed = subprocess.run([str(x) for x in [EXTRACT, 'list-present-paths', root / (a + '.bhd'), key_file('nr', a), names, '/parts/']],
                                capture_output=True, text=True, check=True).stdout.split()
        if listed:
            subprocess.run([str(x) for x in [EXTRACT, root / (a + '.bhd'), root / (a + '.bdt'), key_file('nr', a), scratch, *listed]],
                           stdout=subprocess.DEVNULL, check=True)
    subprocess.run(['pwsh', '-NoProfile', '-File', HERE / 'layout-scan.ps1', '-Root', scratch / 'parts', '-Out', OUT], check=True)
    shutil.rmtree(scratch)
    return load(OUT)


if __name__ == '__main__':
    lib = build()
    print('NR_LAYOUTS', len(lib['models']), 'models')
