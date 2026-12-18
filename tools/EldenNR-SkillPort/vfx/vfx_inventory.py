"""Stage 1: Inventory Relink EST profiles, layers, geometries, textures, child calls, and unsupported/unrendered status."""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))
from vfx_lib import DEFAULT_EFF_PACKS_ROOT, load_relink_effects_pack


def find_profile(profiles: dict[str, Any], key_or_suffix: str):
    if key_or_suffix in profiles:
        return key_or_suffix, profiles[key_or_suffix]
    for k, v in profiles.items():
        if k.endswith(":" + key_or_suffix) or k.endswith(key_or_suffix):
            return k, v
    return None, None


def inventory_profiles(pack_path: Path, target_ids: list[str], follow_calls: bool = True) -> dict[str, Any]:
    eff = load_relink_effects_pack(pack_path)
    profiles = eff["profiles"]

    queue = list(target_ids)
    seen: set[str] = set()
    report_profiles: dict[str, Any] = {}
    used_geoms: set[str] = set()
    used_texs: set[str] = set()
    missing: list[str] = []

    while queue:
        suf = queue.pop(0)
        pk, p = find_profile(profiles, suf)
        if not p:
            missing.append(suf)
            continue
        if pk in seen:
            continue
        seen.add(pk)

        layers_out = []
        renderable_cnt = 0
        unsupported_cnt = 0
        call_targets = []
        for idx, lay in enumerate(p.get("layers", [])):
            r = lay.get("renderer") if isinstance(lay.get("renderer"), dict) else {}
            g = lay.get("geometry") if isinstance(lay.get("geometry"), dict) else {}
            ts = lay.get("texture_settings") or r.get("texture_settings") or {}
            nc = lay.get("native_call") if isinstance(lay.get("native_call"), dict) else {}
            mods = lay.get("modules") if isinstance(lay.get("modules"), dict) else {}
            em = lay.get("emission") or r.get("emission") or {}
            mv = r.get("move") if isinstance(r.get("move"), dict) else {}
            nm = r.get("native_material") if isinstance(r.get("native_material"), dict) else {}
            part = mods.get("PART", {})
            part_f = part.get("fields", part) if isinstance(part, dict) else {}

            rend = bool(lay.get("renderable"))
            if rend:
                renderable_cnt += 1
            elif lay.get("status") == "unsupported":
                unsupported_cnt += 1

            gid = g.get("geometry_id")
            if gid:
                used_geoms.add(gid)

            texs = []
            for k in ("texture_id", "mask_texture_id", "normal_texture_id"):
                if r.get(k):
                    texs.append(f"{k}={r[k]}")
                    used_texs.add(r[k])
            if isinstance(ts, dict):
                for ch_name, tv in ts.items():
                    if not isinstance(tv, dict):
                        continue
                    tids = tv.get("texture_ids") or {}
                    ords = tv.get("exported_ordinals") or []
                    chosen = []
                    for oi in ords:
                        val = tids.get(str(oi)) if isinstance(tids, dict) else (tids[oi] if isinstance(tids, list) and oi < len(tids) else None)
                        if isinstance(val, str):
                            chosen.append(val)
                            used_texs.add(val)
                    if not chosen and tv.get("texture_id"):
                        chosen.append(tv["texture_id"])
                        used_texs.add(tv["texture_id"])
                    if chosen:
                        texs.append(f"{ch_name}={chosen[:2]}{'...' if len(chosen) > 2 else ''}")

            if nc and nc.get("profile_id"):
                call_targets.append(nc["profile_id"])
                if follow_calls and nc["profile_id"] not in seen:
                    queue.append(nc["profile_id"])

            layers_out.append({
                "index": idx,
                "esp_id": lay.get("esp_id"),
                "status": lay.get("status"),
                "renderable": rend,
                "duration": lay.get("duration"),
                "life": lay.get("life") or part_f.get("life"),
                "draw_priority": part_f.get("draw_priority_raw") if isinstance(part_f, dict) else None,
                "mod_keys": list(mods.keys()),
                "geometry": {
                    "kind": g.get("kind"),
                    "id": gid,
                    "epb": g.get("epb_path"),
                    "model_id": g.get("model_id"),
                } if g else None,
                "call": {
                    "kind": nc.get("kind"),
                    "profile_id": nc.get("profile_id"),
                    "call_ids": nc.get("call_ids") or nc.get("target_call_ids"),
                    "delay_frames": em.get("delay_frames"),
                    "pos": nc.get("position") or mv.get("position_raw"),
                    "rot": mv.get("rotation_raw"),
                    "scl": mv.get("scale_raw"),
                } if nc else None,
                "emission": {kk: em.get(kk) for kk in ("count", "delay_frames", "emission_life_frames", "period_base_frames", "loop") if kk in em} if em else None,
                "blend": nm.get("blend_mode"),
                "cull": nm.get("cull_mode"),
                "textures": texs,
                "move": {
                    "pos": mv.get("position_raw"),
                    "rot": mv.get("rotation_raw"),
                    "rot_spd": mv.get("rotation_speed_raw"),
                    "scl": mv.get("scale_raw"),
                    "col": mv.get("color_raw") or mv.get("color"),
                } if mv else None,
                "limits": lay.get("limits"),
            })

        report_profiles[pk] = {
            "duration": p.get("duration"),
            "layer_count": len(layers_out),
            "renderable_count": renderable_cnt,
            "unsupported_count": unsupported_cnt,
            "calls": sorted(set(call_targets)),
            "layers": layers_out,
        }

    geoms_summary = {}
    for gid in sorted(used_geoms):
        gd = eff["geometries"].get(gid)
        if not gd:
            geoms_summary[gid] = {"in_pack": False}
        else:
            geoms_summary[gid] = {
                "in_pack": True,
                "verts": len(gd.get("positions", [])) // 3,
                "tris": len(gd.get("indices", [])) // 3,
                "has_uv": bool(gd.get("uvs") or gd.get("uv")),
                "has_col": bool(gd.get("colors_u8") or gd.get("colors")),
            }

    return {
        "pack": str(pack_path),
        "requested": target_ids,
        "missing": missing,
        "profiles": report_profiles,
        "geometries": geoms_summary,
        "texture_count": len(used_texs),
        "textures": sorted(used_texs),
    }


def format_inventory_text(inv: dict[str, Any]) -> str:
    lines = [f"Pack: {inv['pack']}", f"Requested: {inv['requested']}", f"Missing: {inv['missing']}"]
    for pk, p in inv["profiles"].items():
        lines.append(f"\n==================== {pk} (layers={p['layer_count']}, renderable={p['renderable_count']}, unsupported={p['unsupported_count']}, dur={p['duration']}, calls={p['calls']}) ====================")
        for lay in p["layers"]:
            geom = lay["geometry"]
            gstr = f"geom={geom['id']}({geom['kind']})" if geom else ""
            cstr = f"CALL->{lay['call']['profile_id']} dly={lay['call']['delay_frames']} pos={lay['call']['pos']} rot={lay['call']['rot']} scl={lay['call']['scl']}" if lay["call"] else ""
            lstr = f"limits={lay['limits']}" if lay["limits"] else ""
            lines.append(f"  L{lay['index']:02d} esp={lay['esp_id']} st={lay['status']} rend={lay['renderable']} life={lay['life']} blend={lay['blend']} {gstr} {cstr} {lstr}".rstrip())
            if lay["textures"]:
                lines.append(f"      TEX: {lay['textures']}")
            if lay["emission"]:
                lines.append(f"      EMIF: {lay['emission']}")
    lines.append(f"\nGeometries ({len(inv['geometries'])}):")
    for gid, gm in inv["geometries"].items():
        lines.append(f"  {gid}: {gm}")
    lines.append(f"\nTextures referenced: {inv['texture_count']}")
    return "\n".join(lines) + "\n"


def main():
    ap = argparse.ArgumentParser(description="Inventory Relink EST profiles and layers.")
    ap.add_argument("--work", type=Path, help="Task workspace root (reads <work>/vfx/vfx.json)")
    ap.add_argument("--char", default="pl1400", help="Character ID for default pack")
    ap.add_argument("--pack", type=Path, help="Explicit relink_*_effects.pack.js path")
    ap.add_argument("--profiles", nargs="*", help="Profile IDs or suffixes (e.g. pl1400:5472 core:0661)")
    ap.add_argument("--out-json", type=Path)
    ap.add_argument("--out-txt", type=Path)
    args = ap.parse_args()

    pack = args.pack
    targets = list(args.profiles or [])
    out_json = args.out_json
    out_txt = args.out_txt

    if args.work:
        vfx_dir = args.work / "vfx"
        cfg_path = vfx_dir / "vfx.json"
        if cfg_path.is_file():
            cfg = json.loads(cfg_path.read_text("utf-8"))
            char_id = cfg.get("character", args.char)
            if not pack:
                pack = Path(cfg.get("effectsPack") or (DEFAULT_EFF_PACKS_ROOT / char_id / f"relink_{char_id}_effects.pack.js"))
            if not targets:
                for mv in cfg.get("moves", []):
                    for pid in mv.get("relink", {}).get("profiles", []):
                        if pid not in targets:
                            targets.append(pid)
        out_json = out_json or (vfx_dir / "analysis/relink-inventory.json")
        out_txt = out_txt or (vfx_dir / "analysis/relink-inventory.txt")

    if not pack:
        pack = DEFAULT_EFF_PACKS_ROOT / args.char / f"relink_{args.char}_effects.pack.js"
    assert targets, "No profile IDs specified (pass --profiles or configure moves[*].relink.profiles in vfx.json)"

    inv = inventory_profiles(pack, targets, follow_calls=True)
    txt = format_inventory_text(inv)
    if out_json:
        out_json.parent.mkdir(parents=True, exist_ok=True)
        out_json.write_text(json.dumps(inv, indent=2, ensure_ascii=False), encoding="utf-8")
    if out_txt:
        out_txt.parent.mkdir(parents=True, exist_ok=True)
        out_txt.write_text(txt, encoding="utf-8")
    print(txt)


if __name__ == "__main__":
    main()
