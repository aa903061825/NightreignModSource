"""Stage 7e: Independently decode EVERY mip level of all unpacked TPFs (BC7_UNORM) from the built package."""
from __future__ import annotations

import argparse
import base64
import gzip
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bc7_mode6 import decode_top


def extract_dds_from_tpf(tpf_bytes: bytes) -> bytes:
    idx = tpf_bytes.find(b"DDS ")
    assert idx >= 0, "No DDS magic inside TPF"
    return tpf_bytes[idx:]


def decode_packed_textures(vfx_dir: Path):
    plan = json.loads((vfx_dir / "pack/plan.json").read_text(encoding="utf-8-sig"))
    spec = json.loads((vfx_dir / "preview/spec/v1/spec.json").read_text(encoding="utf-8-sig"))
    unpacked = vfx_dir / "pack/unpacked"

    decoded = {}
    total_mips = 0
    for tkey, tid in plan["textures"].items():
        suf = "n" if spec["textures"][tkey].get("normal") else "a"
        tpf_path = unpacked / f"s{tid}_{suf}.tpf"
        dds = extract_dds_from_tpf(tpf_path.read_bytes())
        h, w = struct.unpack_from("<2I", dds, 12)
        mip_cnt = struct.unpack_from("<I", dds, 28)[0]
        fourcc = dds[84:88]
        assert fourcc == b"DX10", f"Expected DX10 header in {tpf_path.name}"
        dxgi = struct.unpack_from("<I", dds, 128)[0]
        assert dxgi == 98, f"Expected BC7_UNORM (98), got {dxgi}"
        cursor = 148
        levels = []
        cw, ch = w, h
        for lvl in range(mip_cnt):
            nbytes = max(1, (cw + 3) // 4) * max(1, (ch + 3) // 4) * 16
            blk = dds[cursor:cursor + nbytes]
            assert len(blk) == nbytes, f"Truncated mip {lvl} in {tpf_path.name}"
            rgba = decode_top(blk, cw, ch)
            levels.append({"w": cw, "h": ch, "data": base64.b64encode(rgba.tobytes()).decode("ascii")})
            cursor += nbytes
            cw, ch = max(1, cw // 2), max(1, ch // 2)
            total_mips += 1
        lpack = base64.b64encode(gzip.compress(json.dumps(levels).encode("utf-8"), compresslevel=1)).decode("ascii")
        decoded[tkey] = {"w": w, "h": h, "dxgi": dxgi, "normal": bool(spec["textures"][tkey].get("normal")), "levelPack": lpack}

    (vfx_dir / "analysis").mkdir(parents=True, exist_ok=True)
    (vfx_dir / "analysis/decoded-textures.json").write_text(json.dumps(decoded), encoding="utf-8")
    print(f"DECODED_PACKED_TPFS_OK: {len(decoded)} textures, {total_mips} mips decoded independently")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--work", type=Path, required=True, help="VFX directory (<WORK>/vfx)")
    args = ap.parse_args()
    decode_packed_textures(args.work.resolve())


if __name__ == "__main__":
    main()
