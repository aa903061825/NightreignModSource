"""Stage 2: Export trimmed Relink source packs & synced character/weapon motion pairs for 1..N moves."""
from __future__ import annotations

import argparse
import base64
import gzip
import json
import sys
from pathlib import Path
from typing import Any

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from vfx_lib import DEFAULT_EFF_PACKS_ROOT, load_relink_effects_pack

TOOL_ROOT = Path(__file__).resolve().parents[1]
DEFAULT_NATIVE_JSON = TOOL_ROOT / "data/native-571103.json"

SRC_JOINTS = [
    "_000", "_001", "_002", "_003", "_004", "_005",  # Pelvis -> Spine -> Head
    "_007", "_008", "_009",                          # R arm
    "_00b", "_00c", "_00d",                          # L arm
    "_00e", "_00f", "_010", "_011",                  # R leg
    "_012", "_013", "_014", "_015",                  # L leg
]
SRC_SEGMENTS = [
    (0, 1), (1, 2), (2, 3), (3, 4), (4, 5),
    (3, 6), (6, 7), (7, 8),
    (3, 9), (9, 10), (10, 11),
    (0, 12), (12, 13), (13, 14), (14, 15),
    (0, 16), (16, 17), (17, 18), (18, 19),
]
NR_JOINTS = [
    "Pelvis", "Spine", "Spine1", "Spine2", "Neck", "Head",
    "R_UpperArm", "R_Forearm", "R_Hand",
    "L_UpperArm", "L_Forearm", "L_Hand",
    "R_Thigh", "R_Calf", "R_Foot", "R_Toe0",
    "L_Thigh", "L_Calf", "L_Foot", "L_Toe0",
]


def _resolve_profile_key(profiles: dict[str, Any], pid: str) -> str | None:
    if pid in profiles:
        return pid
    for k in profiles:
        if k.endswith(":" + pid) or k.endswith(pid):
            return k
    return None


def _collect_profiles_closure(eff: dict[str, Any], seed_ids: list[str]) -> list[str]:
    profiles = eff["profiles"]
    queue = list(seed_ids)
    seen: list[str] = []
    seen_set: set[str] = set()
    while queue:
        pid = queue.pop(0)
        pk = _resolve_profile_key(profiles, pid)
        if not pk or pk in seen_set:
            continue
        seen_set.add(pk)
        seen.append(pk)
        for lay in profiles[pk].get("layers", []):
            nc = lay.get("native_call")
            if isinstance(nc, dict) and nc.get("profile_id"):
                if nc["profile_id"] not in seen_set:
                    queue.append(nc["profile_id"])
    return seen


def _find_timeline_template(eff: dict[str, Any], profile_id: str, seq_suffix: str | None = None) -> dict[str, Any] | None:
    best = None
    for ev in eff.get("timeline", []):
        if ev.get("profile_id") != profile_id:
            continue
        sp = str(ev.get("sequence_path") or ev.get("source", {}).get("path") or "")
        if seq_suffix and sp.endswith(seq_suffix):
            return dict(ev)
        if best is None:
            best = dict(ev)
    return best


def export_relink_move_pack(eff: dict[str, Any], eff_dir: Path, mv_cfg: dict[str, Any], out_path: Path) -> dict[str, Any]:
    rl = mv_cfg["relink"]
    seed_profiles = list(rl.get("profiles", []))
    for ev in rl.get("timeline", []):
        if ev.get("profile_id") and ev["profile_id"] not in seed_profiles:
            seed_profiles.append(ev["profile_id"])
    keep_keys = _collect_profiles_closure(eff, seed_profiles)

    keep_profs = {}
    need_geoms: set[str] = set()
    need_texs: set[str] = set()
    for pk in keep_keys:
        p = eff["profiles"][pk]
        keep_profs[pk] = p
        for lay in p.get("layers", []):
            gid = (lay.get("geometry") or {}).get("geometry_id")
            if gid:
                need_geoms.add(gid)
            r = lay.get("renderer") or {}
            for k in ("texture_id", "mask_texture_id", "normal_texture_id"):
                if r.get(k):
                    need_texs.add(r[k])
            if not r.get("blur_plan"):
                for ch_name, setting in (r.get("texture_settings") or {}).items():
                    if (r.get("native_init") or {}).get("texture_channel_sources", {}).get(ch_name) == "skipped":
                        continue
                    tids = setting.get("texture_ids") or {}
                    for ord_i in (setting.get("exported_ordinals") or []):
                        v = tids.get(str(ord_i)) if isinstance(tids, dict) else (tids[ord_i] if isinstance(tids, list) and ord_i < len(tids) else None)
                        if isinstance(v, str):
                            need_texs.add(v)
            fp = r.get("fixed_plan") or {}
            if fp.get("noise_texture_id"):
                need_texs.add(fp["noise_texture_id"])

    for k in eff["textures"]:
        if "perlin" in k.lower():
            need_texs.add(k)

    keep_geoms = {k: eff["geometries"][k] for k in need_geoms if k in eff["geometries"]}
    keep_texs = {}
    for k in sorted(need_texs):
        if k not in eff["textures"]:
            continue
        tm = dict(eff["textures"][k])
        rg = tm.get("rgba")
        if rg and (eff_dir / rg).is_file():
            raw_bytes = (eff_dir / rg).read_bytes()
            tm["rgba_base64"] = base64.b64encode(raw_bytes).decode("ascii")
            tm.pop("dds", None)
            tm.pop("preview", None)
        keep_texs[k] = tm

    timeline = []
    for idx, ev_spec in enumerate(rl.get("timeline", [])):
        pk = _resolve_profile_key(eff["profiles"], ev_spec["profile_id"])
        assert pk, f"Profile not found in pack: {ev_spec['profile_id']}"
        tpl = _find_timeline_template(eff, pk, ev_spec.get("sequenceSuffix"))
        ev = dict(tpl) if tpl else {
            "id": f"ev_{idx}_{pk.split(':')[-1]}",
            "profile_id": pk,
            "native_model_id": mv_cfg.get("character", "pl1400"),
            "native_context_selector": 0,
            "position": [0.0, 0.0, 0.0],
            "rotation": [0.0, 0.0, 0.0],
            "scale": [1.0, 1.0, 1.0],
        }
        ev["profile_id"] = pk
        t0 = float(ev_spec.get("start", ev_spec.get("time", 0.0)))
        ev["time"] = t0
        ev["start"] = t0
        if "id" in ev_spec:
            ev["id"] = ev_spec["id"]
        else:
            ev["id"] = f"{mv_cfg['id']}_ev{idx}_{pk.split(':')[-1]}"
        if "offset" in ev_spec:
            ev["position"] = list(ev_spec["offset"])
        if "rotation" in ev_spec:
            ev["rotation"] = list(ev_spec["rotation"])
        if "scale" in ev_spec:
            s = ev_spec["scale"]
            ev["scale"] = [s, s, s] if isinstance(s, (int, float)) else list(s)
        if "stopRules" in ev_spec:
            ev["native_stop_rules"] = ev_spec["stopRules"]
        if "worldFixed" in ev_spec:
            ev["worldFixed"] = bool(ev_spec["worldFixed"])
        if "anchorMode" in ev_spec:
            ev["anchorMode"] = ev_spec["anchorMode"]
        if "trajectory" in ev_spec:
            ev["trajectory"] = ev_spec["trajectory"]
        if "anchorOffset" in ev_spec:
            ev["anchorOffset"] = list(ev_spec["anchorOffset"])
        timeline.append(ev)

    src_pack = {
        "profiles": keep_profs,
        "geometries": keep_geoms,
        "textures": keep_texs,
        "native_fixed_programs": eff.get("native_fixed_programs"),
        "native_blend_tables": eff.get("native_blend_tables"),
        "timeline": timeline,
    }
    out_path.parent.mkdir(parents=True, exist_ok=True)
    src_gz = gzip.compress(json.dumps(src_pack, separators=(",", ":")).encode("utf-8"), compresslevel=6)
    out_path.write_bytes(src_gz)
    return {"bytes": len(src_gz), "profiles": len(keep_profs), "geoms": len(keep_geoms), "textures": len(keep_texs), "events": len(timeline)}


def export_motion_pair(work_root: Path, mv_cfg: dict[str, Any], out_path: Path) -> dict[str, Any]:
    mot = mv_cfg["motion"]
    src_dir = (work_root / mot["srcDir"]).resolve()
    ret_dir = (work_root / mot["retDir"]).resolve()
    native_json = Path(mot.get("nrNativeJson") or DEFAULT_NATIVE_JSON)

    src_meta = json.loads((src_dir / "meta.json").read_text("utf-8"))
    src_pose = np.load(src_dir / "pose.npy")
    src_wep = np.load(src_dir / "weapon.npy")
    src_names = src_meta["names"]
    SP = {n: i for i, n in enumerate(src_names)}

    src_j_idx = [SP[n] for n in SRC_JOINTS]
    src_pos_frames = np.round(src_pose[:, src_j_idx][:, :, :3, 3], 4).tolist()
    blade_tip = np.array(src_meta.get("bladeTip", [0.0, 0.0, 1.15]), float)
    if np.linalg.norm(blade_tip) < 0.2:
        blade_tip = np.array([0.0, 0.0, 1.15])
    src_wep_hilt = np.round(src_wep[:, :3, 3], 4).tolist()
    src_wep_tip = np.round(src_wep[:, :3, 3] + np.einsum("fij,j->fi", src_wep[:, :3, :3], blade_tip), 4).tolist()

    src_root_pos = np.zeros((len(src_pose), 3))
    src_root_pos[:, 0] = src_pose[:, SP["_000"], 0, 3]
    src_root_pos[:, 2] = src_pose[:, SP["_000"], 2, 3]
    src_pelvis_pos = np.round(src_pose[:, SP["_000"], :3, 3], 4).tolist()
    r900_idx = SP.get("_900", 0)
    src_root3d_pos = np.round(src_pose[:, r900_idx, :3, 3], 4).tolist()

    nr_ret = json.loads((ret_dir / "retarget.json").read_text("utf-8"))
    nr_nm = json.loads(native_json.read_text("utf-8"))
    nr_T = np.load(ret_dir / "T.npy")
    nr_G = np.load(ret_dir / "G.npy")
    nr_mot = np.array(nr_ret["motion"], float)
    NP = {n: i for i, n in enumerate(nr_nm["names"])}

    nr_j_idx = [NP[n] for n in NR_JOINTS]
    nr_world_j = nr_T[:, nr_j_idx, :] + nr_mot[:, None, :3]
    rw_idx = NP["R_Weapon"]
    nr_wep_hilt = nr_T[:, rw_idx, :] + nr_mot[:, :3]
    nr_wep_tip = nr_wep_hilt + np.einsum("fij,j->fi", nr_G[:, rw_idx, :, :], np.array([0.0, 1.20, 0.0]))

    motion_data = {
        "fps": 60,
        "frames": int(len(src_pose)),
        "duration": float(nr_ret["duration"]),
        "segments": SRC_SEGMENTS,
        "src": {
            "joints": src_pos_frames,
            "wepHilt": src_wep_hilt,
            "wepTip": src_wep_tip,
            "rootGround": np.round(src_root_pos, 4).tolist(),
            "root3D": src_root3d_pos,
            "pelvisPos": src_pelvis_pos,
        },
        "nr": {
            "joints": np.round(nr_world_j, 4).tolist(),
            "wepHilt": np.round(nr_wep_hilt, 4).tolist(),
            "wepTip": np.round(nr_wep_tip, 4).tolist(),
            "rootMotion": np.round(nr_mot[:, :3], 4).tolist(),
        },
    }
    out_path.parent.mkdir(parents=True, exist_ok=True)
    mot_gz = gzip.compress(json.dumps(motion_data, separators=(",", ":")).encode("utf-8"), compresslevel=6)
    out_path.write_bytes(mot_gz)
    return {"bytes": len(mot_gz), "frames": motion_data["frames"], "duration": motion_data["duration"]}


def export_all(work_root: Path, only_move: str | None = None):
    vfx_dir = work_root / "vfx"
    cfg = json.loads((vfx_dir / "vfx.json").read_text("utf-8"))
    char_id = cfg.get("character", "pl1400")
    pack_path = Path(cfg.get("effectsPack") or (DEFAULT_EFF_PACKS_ROOT / char_id / f"relink_{char_id}_effects.pack.js"))
    eff_dir = Path(cfg.get("effectsDir") or (DEFAULT_EFF_PACKS_ROOT / char_id / "effects"))
    data_out = vfx_dir / "preview/data"
    data_out.mkdir(parents=True, exist_ok=True)

    print(f"Loading Relink effects pack: {pack_path}")
    eff = load_relink_effects_pack(pack_path)

    for mv in cfg["moves"]:
        if only_move and mv["id"] != only_move:
            continue
        src_out = data_out / f"relink_source_{mv['id']}.json.gz"
        mot_out = data_out / f"motion_pair_{mv['id']}.json.gz"
        s_info = export_relink_move_pack(eff, eff_dir, mv, src_out)
        m_info = export_motion_pair(work_root, mv, mot_out)
        print(f"  [{mv['id']}] source={s_info['bytes']/1e6:.2f}MB ({s_info['profiles']}p/{s_info['geoms']}g/{s_info['textures']}t/{s_info['events']}ev) | motion={m_info['bytes']/1024:.1f}KB ({m_info['frames']}f, {m_info['duration']:.3f}s)")


def main():
    ap = argparse.ArgumentParser(description="Export trimmed Relink source packs & motion pairs for preview.")
    ap.add_argument("--work", type=Path, required=True)
    ap.add_argument("--move", default=None)
    args = ap.parse_args()
    export_all(args.work.resolve(), args.move)


if __name__ == "__main__":
    main()
