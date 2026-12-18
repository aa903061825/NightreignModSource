"""Stage 3a: Encode all spec PNG textures to BC7_UNORM (DXGI 98) DDS with complete mip chains and decode verification."""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bc7_mode6 import encode_blocks, decode_top


def build_textures(vfx_dir: Path, spec_rel: str = "preview/spec/v1"):
    spec_dir = vfx_dir / spec_rel
    spec = json.loads((spec_dir / "spec.json").read_text(encoding="utf-8-sig"))
    plan = json.loads((vfx_dir / "pack/plan.json").read_text(encoding="utf-8-sig"))
    out_dir = vfx_dir / "pack/dds"
    out_dir.mkdir(parents=True, exist_ok=True)
    (vfx_dir / "analysis").mkdir(parents=True, exist_ok=True)
    cache_dir = out_dir / "_cache"
    cache_dir.mkdir(parents=True, exist_ok=True)
    prev_by_hash = {}
    prev_path = vfx_dir / "analysis/texture-build.json"
    if prev_path.is_file():
        for row in json.loads(prev_path.read_text(encoding="utf-8")).get("textures") or []:
            prev_f = out_dir / f"s{row.get('id')}_{row.get('suffix')}.dds"
            prev_sig = out_dir / f"s{row.get('id')}_{row.get('suffix')}.dds.sha256"
            if prev_f.is_file() and prev_sig.is_file():
                h_prev = prev_sig.read_text(encoding="utf-8").strip()
                prev_by_hash[h_prev] = (prev_f.read_bytes(), row)

    rows = []
    reused = 0
    for k, tid in plan["textures"].items():
        t = spec["textures"][k]
        png_path = spec_dir / t["file"]
        policy = t.get("mips", "box")
        suf = "n" if t.get("normal") else "a"
        src_hash = hashlib.sha256(png_path.read_bytes() + f"|{policy}|{suf}".encode()).hexdigest()
        dds_path = out_dir / f"s{tid}_{suf}.dds"
        sig_f = out_dir / f"s{tid}_{suf}.dds.sha256"
        cache_dds = cache_dir / f"{src_hash}.dds"
        cache_meta = cache_dir / f"{src_hash}.json"
        if cache_dds.is_file() and cache_meta.is_file():
            raw = cache_dds.read_bytes()
            dds_path.write_bytes(raw)
            sig_f.write_text(src_hash, encoding="utf-8")
            meta = json.loads(cache_meta.read_text(encoding="utf-8"))
            rows.append({**meta, "texture": k, "id": tid, "suffix": suf})
            reused += 1
            continue
        if src_hash in prev_by_hash:
            raw, prev_row = prev_by_hash[src_hash]
            dds_path.write_bytes(raw)
            sig_f.write_text(src_hash, encoding="utf-8")
            cache_dds.write_bytes(raw)
            cache_meta.write_text(json.dumps(prev_row), encoding="utf-8")
            rows.append({**prev_row, "texture": k, "id": tid, "suffix": suf})
            reused += 1
            continue
        im = Image.open(png_path).convert("RGBA")
        w, h = im.size
        src = np.array(im)
        a = src.copy()
        blocks, levels = [], []
        while True:
            b = encode_blocks(a)
            blocks.append(b)
            levels.append({"w": a.shape[1], "h": a.shape[0], "bytes": len(b)})
            dec = decode_top(b, a.shape[1], a.shape[0])
            assert dec.shape == a.shape
            if a.shape[:2] == (1, 1):
                break
            H2, W2 = max(1, a.shape[0] // 2), max(1, a.shape[1] // 2)
            if policy == "point":
                a = a[(np.arange(H2) * a.shape[0] / H2).astype(int)[:, None],
                      (np.arange(W2) * a.shape[1] / W2).astype(int)[None, :]]
            else:
                af = a.astype(np.float32)
                if a.shape[0] > 1 and a.shape[1] > 1:
                    a = np.rint(0.25 * (af[0::2, 0::2] + af[1::2, 0::2] + af[0::2, 1::2] + af[1::2, 1::2])).clip(0, 255).astype(np.uint8)
                elif a.shape[0] > 1:
                    a = np.rint(0.5 * (af[0::2, :] + af[1::2, :])).clip(0, 255).astype(np.uint8)
                else:
                    a = np.rint(0.5 * (af[:, 0::2] + af[:, 1::2])).clip(0, 255).astype(np.uint8)
        header = struct.pack("<7I11I", 124, 0xA1007, h, w, len(blocks[0]), 0, len(blocks), *([0] * 11))
        raw = (
            b"DDS "
            + header
            + struct.pack("<II4s5I", 32, 4, b"DX10", 0, 0, 0, 0, 0)
            + struct.pack("<5I", 0x401008, 0, 0, 0, 0)
            + struct.pack("<5I", 98, 3, 0, 1, 0)
            + b"".join(blocks)
        )
        dds_path.write_bytes(raw)
        sig_f.write_text(src_hash, encoding="utf-8")
        cache_dds.write_bytes(raw)
        d = decode_top(blocks[0], w, h)
        assert np.array_equal(np.array(Image.open(dds_path).convert("RGBA")), d)
        mae = np.abs(d.astype(float) - src).mean((0, 1))
        row_obj = {
            "texture": k, "id": tid, "suffix": suf, "w": w, "h": h,
            "mips": policy, "levels": levels, "dxgi": 98,
            "mae": [round(float(x), 3) for x in mae],
        }
        cache_meta.write_text(json.dumps(row_obj), encoding="utf-8")
        rows.append(row_obj)
        print(f"  {k:22s} s{tid}_{suf}.dds ({w}x{h}, {len(levels)} mips) MAE_max={float(mae.max()):.3f}", flush=True)

    (vfx_dir / "analysis/texture-build.json").write_text(
        json.dumps({"status": "PASS", "count": len(rows), "textures": rows}, indent=2), encoding="utf-8"
    )
    print(f"TEXTURES_OK: {len(rows)} BC7 DDS files (reused={reused})")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--work", type=Path, required=True, help="VFX directory (<WORK>/vfx)")
    args = ap.parse_args()
    build_textures(args.work.resolve())


if __name__ == "__main__":
    main()
