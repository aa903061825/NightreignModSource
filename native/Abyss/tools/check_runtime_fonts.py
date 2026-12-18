"""Verify the delivered font/pak bytes against current maintained C++ literals."""
from __future__ import annotations
import argparse, hashlib, json, sys
from pathlib import Path
from build_phase1_assets import literal_characters, cmap_lookup

def sha(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()

def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument('--source', type=Path, default=Path(__file__).resolve().parents[1])
    group = ap.add_mutually_exclusive_group(required=True)
    group.add_argument('--assets', type=Path)
    group.add_argument('--package', type=Path)
    ap.add_argument('--report', type=Path, required=True)
    a = ap.parse_args()
    root = a.source.resolve(strict=True)
    assets = (a.assets if a.assets else a.package/'native/Abyss').resolve(strict=True)
    codes = literal_characters(root)
    rows = []
    for name in ('NotoSerifSC-Regular.ttf', 'NotoSerifSC-SemiBold.ttf'):
        path = assets/'fonts'/name
        raw = path.read_bytes()
        missing = sorted(c for c in codes if not cmap_lookup(raw,c))
        rows.append(dict(path=str(path), sha256=sha(path), bytes=len(raw),
                         charactersChecked=len(codes), missingGlyphs=missing))
    license_path = assets/'fonts/OFL.txt'
    if not license_path.is_file():
        raise RuntimeError('Delivered font license is missing')
    sys.path.insert(0,str(root.parent))
    from abyss_assets import read_archive
    pak = assets/'abyss_ui.pak'
    raw, sprites = read_archive(pak)
    report = dict(status='PASS' if all(not r['missingGlyphs'] for r in rows) else 'FAIL',
                  sourceRoot=str(root), assetsRoot=str(assets), requiredCodepoints=sorted(codes),
                  fonts=rows, licenseSha256=sha(license_path),
                  archive=dict(path=str(pak),sha256=sha(pak),bytes=len(raw),sprites=len(sprites)),
                  gameLaunched=False)
    a.report.parent.mkdir(parents=True,exist_ok=True)
    a.report.write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    if report['status'] != 'PASS':
        raise RuntimeError('Delivered font lacks source characters: '+json.dumps(rows,ensure_ascii=False))
    print(json.dumps(dict(status='PASS',charactersChecked=len(codes),fonts=len(rows),
                          pakSha256=report['archive']['sha256']),ensure_ascii=False))

if __name__ == '__main__':
    main()
