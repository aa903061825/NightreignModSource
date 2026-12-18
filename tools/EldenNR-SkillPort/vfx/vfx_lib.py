"""Reusable VFX math, mesh, Relink texture/UV, S[Magic_Dagger], and ComponentReplay plan helpers."""
from __future__ import annotations

import base64
import gzip
import hashlib
import json
import math
import re
import sys
from pathlib import Path
from typing import Any, Callable

import numpy as np
from PIL import Image, ImageFilter

import os
DEFAULT_GAME_ROOT = Path(os.environ.get("RELINK_GAME", Path(__file__).resolve().parents[3] / "inputs/relink"))
_VIEWER = Path(os.environ.get("UNITY_VIEWER", Path(__file__).resolve().parents[2] / "UnityAssetViewer"))
DEFAULT_VIEWER_TOOLS = _VIEWER / "tools"
DEFAULT_EFF_PACKS_ROOT = _VIEWER / "data/granblue_fantasy_relink/packs/characters"

C_MIR = np.diag([-1.0, 1.0, 1.0])  # Relink -> NR dmy 900 FXR local space (x->-x, y->y, z->z)

BANK_DLC01 = "sfx/sfxbnd_commoneffects_dlc01.ffxbnd.dcx"
MAT_BANK = "material/allmaterial.matbinbnd.dcx"


# ---------------- Math & Geometry Helpers ----------------

def euler_zyx_mat(deg: list[float] | tuple[float, float, float]) -> np.ndarray:
    """Relink ZYX Euler (qZ * qY * qX) matching relink_effect.js & relink_model.py."""
    rx, ry, rz = [math.radians(a) for a in deg]
    cx, sx = math.cos(rx), math.sin(rx)
    cy, sy = math.cos(ry), math.sin(ry)
    cz, sz = math.cos(rz), math.sin(rz)
    Rx = np.array([[1.0, 0.0, 0.0], [0.0, cx, -sx], [0.0, sx, cx]])
    Ry = np.array([[cy, 0.0, sy], [0.0, 1.0, 0.0], [-sy, 0.0, cy]])
    Rz = np.array([[cz, -sz, 0.0], [sz, cz, 0.0], [0.0, 0.0, 1.0]])
    return Rz @ Ry @ Rx


def mat_to_euler_yxz_deg(R: np.ndarray) -> list[float]:
    """Extract YXZ Euler angles (degrees) matching Three.js Euler('YXZ') / NR FXR."""
    m12 = float(np.clip(R[1, 2], -1.0, 1.0))
    x = math.asin(-m12)
    if abs(m12) < 0.9999999:
        y = math.atan2(R[0, 2], R[2, 2])
        z = math.atan2(R[1, 0], R[1, 1])
    else:
        y = math.atan2(-R[2, 0], R[0, 0])
        z = 0.0
    return [math.degrees(x), math.degrees(y), math.degrees(z)]


def damped_spin_samples(rv0_deg_per_frame: float, mult: float, duration_s: float = 1.0) -> list[tuple[float, float]]:
    """Exact Relink motionSample(skipFirst=true):
    Frame 0->1 (age=0) skips update (rot[1]=0); frame k->k+1 (age=k>=1) does rv*=mult; rot+=rv.
    Emits exact 60Hz points for first 30 frames (0..0.50s) so FXR NodeSpin matches Relink < 0.1 deg."""
    n_f = int(math.ceil(duration_s * 60))
    rot_f = [0.0] * (n_f + 1)
    rv = float(rv0_deg_per_frame)
    acc = 0.0
    for i in range(2, n_f + 1):
        rv *= mult
        acc += rv
        rot_f[i] = acc
    pts = [(round(i / 60.0, 5), round(rot_f[i], 4)) for i in range(min(31, n_f + 1))]
    for f_extra in (36, 48, 60):
        if f_extra <= n_f:
            pts.append((round(f_extra / 60.0, 5), round(rot_f[f_extra], 4)))
    if n_f > 60:
        f_cur = 72
        while f_cur < n_f:
            pts.append((round(f_cur / 60.0, 5), round(rot_f[f_cur], 4)))
            f_cur += 12
        pts.append((round(n_f / 60.0, 5), round(rot_f[n_f], 4)))
    return pts


def finalize_mesh(pos, nrm, uv, ix, vc_alpha=None) -> dict[str, Any]:
    """Ensure clean unit normals, WebGL-positive (cr.N > 0) winding that SURVIVES float32 position
    and signed-Byte4 (1/127) FLVER normal quantization (so FLVER swap makes 100% <0, 0 pos, 0 zero),
    valid tangents, and zero degenerate triangles."""
    v = np.asarray(pos, dtype=np.float64).reshape(-1, 3)
    u = np.asarray(uv, dtype=np.float64).reshape(-1, 2)
    tri = np.asarray(ix, dtype=np.int64).reshape(-1, 3)

    def _quant_n(arr: np.ndarray) -> np.ndarray:
        return np.round(np.clip(arr, -1.0, 1.0) * 127.0) / 127.0

    # Filter triangles degenerate in float32 (matching SoulsFormats FLVER2 Vector3 storage)
    v32 = v.astype(np.float32).astype(np.float64)
    cr32 = np.cross(v32[tri[:, 1]] - v32[tri[:, 0]], v32[tri[:, 2]] - v32[tri[:, 0]])
    lens32 = np.linalg.norm(cr32, axis=1)
    keep = lens32 > 1e-7
    tri = tri[keep]
    cr32 = cr32[keep]
    lens32 = lens32[keep]

    if nrm is None:
        n = np.zeros_like(v)
        for (a, b, c), g in zip(tri, cr32):
            n[a] += g
            n[b] += g
            n[c] += g
        nl = np.linalg.norm(n, axis=1, keepdims=True)
        n = np.where(nl > 1e-10, n / np.maximum(nl, 1e-10), np.array([0.0, 1.0, 0.0]))
    else:
        n = np.asarray(nrm, dtype=np.float64).reshape(-1, 3).copy()
        nl = np.linalg.norm(n, axis=1, keepdims=True)
        n = np.where(nl > 1e-10, n / np.maximum(nl, 1e-10), np.array([0.0, 1.0, 0.0]))

    dots = (cr32 * n[tri].sum(1)).sum(1)
    bad = np.abs(dots) < 1e-10
    for t_idx, g, gl in zip(tri[bad], cr32[bad], lens32[bad]):
        n[t_idx] = g / gl
    dots = (cr32 * n[tri].sum(1)).sum(1)
    flip = dots < 0
    tri[flip] = tri[flip][:, [0, 2, 1]]

    cr2 = np.cross(v32[tri[:, 1]] - v32[tri[:, 0]], v32[tri[:, 2]] - v32[tri[:, 0]])
    lens2 = np.linalg.norm(cr2, axis=1)
    cr2_u = cr2 / np.maximum(lens2[:, None], 1e-12)
    nq = _quant_n(n)
    dq = (cr2_u * nq[tri].sum(1)).sum(1)
    dq_raw = (cr2 * nq[tri].sum(1)).sum(1)

    if not (np.all(dq > 0.02) and np.all(dq_raw > 1e-9)):
        n_clean = np.zeros_like(v)
        for (a, b, c), g in zip(tri, cr2):
            n_clean[a] += g
            n_clean[b] += g
            n_clean[c] += g
        nl = np.linalg.norm(n_clean, axis=1, keepdims=True)
        n = np.where(nl > 1e-10, n_clean / np.maximum(nl, 1e-10), np.array([0.0, 1.0, 0.0]))
        nq = _quant_n(n)
        dq = (cr2_u * nq[tri].sum(1)).sum(1)
        dq_raw = (cr2 * nq[tri].sum(1)).sum(1)
        still = (dq <= 0.02) | (dq_raw <= 1e-9)
        if np.any(still):
            tri_list = []
            v_list, n_list, u_list = v.tolist(), n.tolist(), u.tolist()
            vc_list = (np.ones(len(v)) if vc_alpha is None else np.asarray(vc_alpha, float)).tolist()
            for ti_i, (a, b, c) in enumerate(tri):
                if still[ti_i]:
                    fn = cr2_u[ti_i].tolist()
                    base_i = len(v_list)
                    for idx_old in (a, b, c):
                        v_list.append(v_list[idx_old])
                        n_list.append(fn)
                        u_list.append(u_list[idx_old])
                        vc_list.append(vc_list[idx_old])
                    tri_list.append([base_i, base_i + 1, base_i + 2])
                else:
                    tri_list.append([int(a), int(b), int(c)])
            v = np.asarray(v_list, dtype=np.float64)
            n = np.asarray(n_list, dtype=np.float64)
            u = np.asarray(u_list, dtype=np.float64)
            tri = np.asarray(tri_list, dtype=np.int64)
            vc_alpha = np.asarray(vc_list, dtype=np.float64)
            v32 = v.astype(np.float32).astype(np.float64)
            cr2 = np.cross(v32[tri[:, 1]] - v32[tri[:, 0]], v32[tri[:, 2]] - v32[tri[:, 0]])
            lens2 = np.linalg.norm(cr2, axis=1)
            cr2_u = cr2 / np.maximum(lens2[:, None], 1e-12)
            nq = _quant_n(n)
            dq = (cr2_u * nq[tri].sum(1)).sum(1)
            dq_raw = (cr2 * nq[tri].sum(1)).sum(1)
        assert np.all(dq > 0.01) and np.all(dq_raw > 0.0), f"Quantized winding check failed: min dq={dq.min()}, min raw={dq_raw.min()}"

    tangent = np.zeros((len(v), 4), dtype=np.float64)
    tangent[:, 0] = 1.0
    tangent[:, 3] = -1.0
    for a, b, c in tri:
        e1, e2 = v[b] - v[a], v[c] - v[a]
        q1, q2 = u[b] - u[a], u[c] - u[a]
        det = q1[0] * q2[1] - q1[1] * q2[0]
        if abs(det) < 1e-12:
            continue
        t = (e1 * q2[1] - e2 * q1[1]) / det
        bt = (e2 * q1[0] - e1 * q2[0]) / det
        for i in (a, b, c):
            tt = t - n[i] * np.dot(t, n[i])
            tl = np.linalg.norm(tt)
            if tl > 1e-10:
                tt /= tl
                tangent[i, :3] = tt
                tangent[i, 3] = -1.0 if np.dot(np.cross(n[i], tt), bt) >= 0 else 1.0
    for i in range(len(v)):
        if np.linalg.norm(tangent[i, :3]) < 0.5:
            ref = np.array([1.0, 0.0, 0.0]) if abs(n[i, 0]) < 0.9 else np.array([0.0, 1.0, 0.0])
            tt = np.cross(n[i], ref)
            tangent[i, :3] = tt / max(1e-10, np.linalg.norm(tt))

    col = np.ones((len(v), 4), dtype=np.float64)
    if vc_alpha is not None:
        col[:, 3] = np.clip(np.asarray(vc_alpha, dtype=np.float64), 0.0, 1.0)

    return {
        "position": np.round(v, 6).ravel().tolist(),
        "normal": np.round(n, 6).ravel().tolist(),
        "tangent": np.round(tangent, 6).ravel().tolist(),
        "uv": np.round(u, 6).ravel().tolist(),
        "color": np.round(col, 6).ravel().tolist(),
        "index": tri.ravel().tolist(),
        "vertices": int(len(v)),
        "triangles": int(len(tri)),
    }


def transform_relink_mesh(pos, nrm, pivot, rot_emmv_deg, rot_move_deg, scale_xyz, extra_scale: float = 1.0,
                          parent_rot_deg=(0.0, 0.0, 0.0), parent_scale: float = 1.0, pos_offset=(0.0, 0.0, 0.0)):
    """Apply Relink pivot -> local scale -> MOVE rot -> EMMV rot -> parent rot/scale -> pos_offset -> C_MIR (x->-x) -> extra_scale."""
    v = np.asarray(pos, dtype=np.float64).reshape(-1, 3) + np.asarray(pivot, dtype=np.float64)
    S = np.diag(np.asarray(scale_xyz, dtype=np.float64) * float(parent_scale))
    R = euler_zyx_mat(parent_rot_deg) @ euler_zyx_mat(rot_emmv_deg) @ euler_zyx_mat(rot_move_deg)
    M = (extra_scale * C_MIR) @ R @ S
    off = (extra_scale * C_MIR) @ np.asarray(pos_offset, dtype=np.float64)
    v_out = (M @ v.T).T + off
    if nrm is not None:
        N_mat = np.linalg.inv(M).T
        n = np.asarray(nrm, dtype=np.float64).reshape(-1, 3)
        n_out = (N_mat @ n.T).T
        nl = np.linalg.norm(n_out, axis=1, keepdims=True)
        n_out = np.where(nl > 1e-10, n_out / np.maximum(nl, 1e-10), np.array([0.0, 1.0, 0.0]))
    else:
        n_out = None
    return v_out, n_out


def make_disk_mesh(radius: float = 3.0, segs: int = 36) -> dict[str, Any]:
    """Horizontal ground disk mesh in NR FXR local space."""
    pts, uvs, nrms, vca = [[0.0, 0.0, 0.0]], [[0.5, 0.5]], [[0.0, 1.0, 0.0]], [1.0]
    for i in range(segs + 1):
        ang = 2.0 * math.pi * i / segs
        ca, sa = math.cos(ang), math.sin(ang)
        pts.append([radius * ca, 0.0, radius * sa])
        uvs.append([0.5 + 0.5 * ca, 0.5 + 0.5 * sa])
        nrms.append([0.0, 1.0, 0.0])
        vca.append(0.9)
    idx = []
    for i in range(1, segs + 1):
        idx.extend([0, i + 1, i])
    return finalize_mesh(pts, nrms, uvs, idx, vca)


def make_cylinder_mesh(radius_bot: float = 1.0, radius_top: float = 1.0, height: float = 4.0,
                       y0: float = 0.0, segs: int = 32, rings: int = 8) -> dict[str, Any]:
    """Vertical open cylinder / cone mesh (great for pillars, shockwaves, aura rings)."""
    pts, nrms, uvs, vca, idx = [], [], [], [], []
    for r in range(rings + 1):
        v = r / rings
        y = y0 + v * height
        rad = radius_bot * (1.0 - v) + radius_top * v
        for s in range(segs + 1):
            u = s / segs
            ang = 2.0 * math.pi * u
            ca, sa = math.cos(ang), math.sin(ang)
            pts.append([rad * ca, y, rad * sa])
            nrms.append([ca, 0.0, sa])
            uvs.append([u, 1.0 - v])
            vca.append(1.0)
    stride = segs + 1
    for r in range(rings):
        for s in range(segs):
            i0 = r * stride + s
            i1 = i0 + 1
            i2 = i0 + stride
            i3 = i2 + 1
            idx.extend([i0, i1, i2, i1, i3, i2])
    return finalize_mesh(pts, nrms, uvs, idx, vca)


def make_quad_mesh(width: float = 2.0, height: float = 2.0, plane: str = "xy",
                   center=(0.0, 0.0, 0.0)) -> dict[str, Any]:
    """Simple quad mesh on xy, xz, or yz plane."""
    cx, cy, cz = center
    hw, hh = width * 0.5, height * 0.5
    if plane == "xz":
        pts = [[cx - hw, cy, cz - hh], [cx + hw, cy, cz - hh], [cx + hw, cy, cz + hh], [cx - hw, cy, cz + hh]]
        nrm = [[0, 1, 0]] * 4
    elif plane == "yz":
        pts = [[cx, cy - hh, cz - hw], [cx, cy - hh, cz + hw], [cx, cy + hh, cz + hw], [cx, cy + hh, cz - hw]]
        nrm = [[1, 0, 0]] * 4
    else:
        pts = [[cx - hw, cy - hh, cz], [cx + hw, cy - hh, cz], [cx + hw, cy + hh, cz], [cx - hw, cy + hh, cz]]
        nrm = [[0, 0, 1]] * 4
    uvs = [[0, 1], [1, 1], [1, 0], [0, 0]]
    return finalize_mesh(pts, nrm, uvs, [0, 1, 2, 0, 2, 3])


# ---------------- Relink Pack & Texture Helpers ----------------

def load_relink_effects_pack(pack_path: Path | str) -> dict[str, Any]:
    txt = Path(pack_path).read_text("utf-8")
    m = re.search(r'="([^"]+)"', txt)
    assert m, f"No base64 gzip blob in {pack_path}"
    return json.loads(gzip.decompress(base64.b64decode(m.group(1))).decode("utf-8"))


class RelinkAssetLoader:
    """Loads Relink effect geometries and raw RGBA textures from pack + game archive."""

    def __init__(self, char_id: str = "pl1400", pack_path: Path | None = None,
                 effects_dir: Path | None = None, game_root: Path = DEFAULT_GAME_ROOT,
                 src_tex_dir: Path | None = None):
        self.char_id = char_id
        self.pack_path = pack_path or (DEFAULT_EFF_PACKS_ROOT / char_id / f"relink_{char_id}_effects.pack.js")
        self.effects_dir = effects_dir or (DEFAULT_EFF_PACKS_ROOT / char_id / "effects")
        self.game_root = game_root
        self.src_tex_dir = src_tex_dir
        self._eff: dict[str, Any] | None = None
        self._archive = None
        self._tex_png_map: dict[str, Path] = {}
        if src_tex_dir and Path(src_tex_dir).is_dir():
            self._tex_png_map = {p.stem: p for p in Path(src_tex_dir).glob("*.png")}

    @property
    def eff(self) -> dict[str, Any]:
        if self._eff is None:
            self._eff = load_relink_effects_pack(self.pack_path)
        return self._eff

    def _ensure_archive(self):
        if self._archive is None:
            if str(DEFAULT_VIEWER_TOOLS) not in sys.path:
                sys.path.insert(0, str(DEFAULT_VIEWER_TOOLS))
            from relink_source import Archive
            self._archive = Archive(self.game_root)
        return self._archive

    def load_mesh(self, name: str) -> dict[str, Any]:
        if name in self.eff["geometries"]:
            return self.eff["geometries"][name]
        if str(DEFAULT_VIEWER_TOOLS) not in sys.path:
            sys.path.insert(0, str(DEFAULT_VIEWER_TOOLS))
        from relink_model import parse_mesh
        arc = self._ensure_archive()
        mi = arc.read(f"model/ef/{name}/{name}.minfo")
        mm = arc.read(f"model_streaming/lod0/{name}.mmesh")
        return parse_mesh(mi, mm, [], name)

    def load_rgba(self, name: str, size=None) -> np.ndarray:
        """Load source Relink texture RGBA float32 [0..1] either from src_tex_dir PNG or pack effects/*.rgba."""
        im = None
        if self._tex_png_map:
            p = self._tex_png_map.get(name)
            if p is None:
                leaf = re.sub(r"^effect_texture_\d+_", "", name)
                hits = [fp for k, fp in self._tex_png_map.items() if k.endswith("_" + leaf) or k == leaf]
                if len(hits) == 1:
                    p = hits[0]
            if p is not None:
                im = Image.open(p).convert("RGBA")
        if im is None:
            texs = self.eff["textures"]
            tmeta = texs.get(name)
            if tmeta is None:
                leaf = re.sub(r"^effect_texture_\d+_", "", name)
                hits = [v for k, v in texs.items() if k.endswith(leaf) or leaf in k]
                if len(hits) == 1:
                    tmeta = hits[0]
                elif len(hits) > 1:
                    exact = [v for k, v in texs.items() if k.endswith("_" + leaf) or k.endswith("/" + leaf)]
                    if len(exact) == 1:
                        tmeta = exact[0]
            assert tmeta is not None, f"Relink texture not found: {name}"
            rg = tmeta.get("rgba")
            assert rg and (self.effects_dir / rg).is_file(), f"Missing rgba file for {name}: {rg}"
            raw = (self.effects_dir / rg).read_bytes()
            w, h = int(tmeta["width"]), int(tmeta["height"])
            arr = np.frombuffer(raw[: w * h * 4], dtype=np.uint8).reshape(h, w, 4)
            im = Image.fromarray(arr, mode="RGBA")
        if size is not None:
            tgt = (size, size) if isinstance(size, int) else tuple(size)
            if im.size != tgt:
                im = im.resize(tgt, Image.Resampling.LANCZOS)
        return np.asarray(im, dtype=np.float32) / 255.0

    def load_pil(self, name: str) -> Image.Image:
        arr = self.load_rgba(name)
        return Image.fromarray(np.clip(np.round(arr * 255.0), 0, 255).astype(np.uint8), mode="RGBA")


def srgb_to_lin(x: np.ndarray) -> np.ndarray:
    return np.where(x <= 0.04045, x / 12.92, np.power(np.clip((x + 0.055) / 1.055, 0.0, 1.0), 2.4))


def sample_wrap_bilinear(arr: np.ndarray, u_grid: np.ndarray, v_grid: np.ndarray,
                         wrap_s: int = 0, wrap_t: int = 0) -> np.ndarray:
    """Bilinear wrap/clamp sampling matching D3D11/WebGL flipY=false (wrap=0: repeat, wrap=1: clamp)."""
    h, w = arr.shape[:2]
    uu = np.clip(u_grid, 0.0, 0.999999) if wrap_s == 1 else np.mod(u_grid, 1.0)
    vv = np.clip(v_grid, 0.0, 0.999999) if wrap_t == 1 else np.mod(v_grid, 1.0)
    x = np.clip(uu * w - 0.5, 0.0, w - 1.0) if wrap_s == 1 else (uu * w - 0.5)
    y = np.clip(vv * h - 0.5, 0.0, h - 1.0) if wrap_t == 1 else (vv * h - 0.5)
    x0 = np.floor(x).astype(np.int32)
    y0 = np.floor(y).astype(np.int32)
    fx = (x - x0)[..., None]
    fy = (y - y0)[..., None]
    x0m = np.clip(x0, 0, w - 1) if wrap_s == 1 else np.mod(x0, w)
    x1m = np.clip(x0 + 1, 0, w - 1) if wrap_s == 1 else np.mod(x0 + 1, w)
    y0m = np.clip(y0, 0, h - 1) if wrap_t == 1 else np.mod(y0, h)
    y1m = np.clip(y0 + 1, 0, h - 1) if wrap_t == 1 else np.mod(y0 + 1, h)
    c00 = arr[y0m, x0m]
    c10 = arr[y0m, x1m]
    c01 = arr[y1m, x0m]
    c11 = arr[y1m, x1m]
    return (c00 * (1 - fx) + c10 * fx) * (1 - fy) + (c01 * (1 - fx) + c11 * fx) * fy


def relink_texture_uv(u, v, sx: float, sy: float, ox: float, oy: float, roll_deg: float):
    """Exact Relink relink_texture_animation.js uv() roll -> scale -> offset."""
    roll = (roll_deg / 90.0) % 4.0

    def mix(ax, ay, bx, by, t):
        t = float(np.clip(t, 0.0, 1.0))
        return ax + (bx - ax) * t, ay + (by - ay) * t

    qx, qy = mix(u, v, v, 1.0 - u, roll)
    qx, qy = mix(qx, qy, 1.0 - u, 1.0 - v, roll - 1.0)
    qx, qy = mix(qx, qy, 1.0 - v, u, roll - 2.0)
    qx, qy = mix(qx, qy, u, v, roll - 3.0)
    return qx * sx + ox, qy * sy + oy


def relink_color_correction(rgb_lin: np.ndarray, cc_y: float) -> np.ndarray:
    """Exact Relink base_shader.pso m_ColorCorrection.y desaturation."""
    lum = (rgb_lin[..., 0] * 0.298912 + rgb_lin[..., 1] * 0.586611 + rgb_lin[..., 2] * 0.114478)[..., None]
    return rgb_lin * (1.0 - cc_y) + lum * cc_y


def blur_arr(arr: np.ndarray, radius: float) -> np.ndarray:
    if radius <= 0:
        return arr
    u8 = np.clip(np.round(arr * 255.0), 0, 255).astype(np.uint8)
    out = Image.fromarray(u8).filter(ImageFilter.GaussianBlur(radius=radius))
    return np.asarray(out, dtype=np.float32) / 255.0


def save_tex(tex_out: Path, key: str, arr: np.ndarray, mips: str = "box", is_normal: bool = False) -> dict[str, Any]:
    tex_out.mkdir(parents=True, exist_ok=True)
    arr_u8 = np.clip(np.round(arr * 255.0), 0, 255).astype(np.uint8)
    im = Image.fromarray(arr_u8)
    out_path = tex_out / f"{key}.png"
    im.save(out_path)
    return {
        "file": f"tex/{key}.png",
        "w": im.size[0],
        "h": im.size[1],
        "mips": mips,
        "normal": is_normal,
        "sha256": hashlib.sha256(out_path.read_bytes()).hexdigest(),
    }


def radial_mask(w: int, h: int | None = None) -> np.ndarray:
    if h is None:
        h = w
    yy, xx = np.mgrid[:h, :w]
    u = (xx + 0.5) / w * 2.0 - 1.0
    v = (yy + 0.5) / h * 2.0 - 1.0
    r = np.sqrt(u * u + v * v)
    return np.clip(1.0 - np.clip((r - 0.55) / 0.45, 0.0, 1.0), 0.0, 1.0) ** 1.5


# ---------------- Native S[Magic_Dagger] & Curve Helpers ----------------

def lin_to_matbin(rgb_lin) -> list[float]:
    """Exact inverse of nightreign.exe @ 0x141e3037f powf(color_6/8, 2.2f)."""
    return [round(float(max(0.0, c) ** (1.0 / 2.2)), 5) for c in rgb_lin]


def magic_dagger_statics(colA_lin, strA, colB_lin, strB, emis, alpha_target,
                         flow_str=0.008, flow_spd=0.10, scrollA=(0.0, 0.0), scrollB=(0.0, 0.0),
                         scrollM=(0.06, -0.02), time_scale=1.0, fres=(1.0, 1.0), fres_pow=2.5) -> dict[str, Any]:
    red_sum = max(0.0002, strA * colA_lin[0] + strB * colB_lin[0])
    f2 = alpha_target / red_sum
    return {
        "color_6": lin_to_matbin(colA_lin) + [1.0],
        "color_8": lin_to_matbin(colB_lin) + [1.0],
        "float_1": round(emis, 5),
        "float_2": round(f2, 5),
        "float_3": round(strA, 5),
        "float_4": round(strB, 5),
        "float_5": 1.0,
        "float_6": 0.01,
        "float_7": round(time_scale, 5),
        "float_8": 90.0,
        "float_10": 100.0,
        "float_11": 0.0,
        "float_12": round(fres_pow, 5),
        "float_13": round(fres[0], 5),
        "float_14": round(fres[1], 5),
        "float_16": 0.0,
        "float_19": round(flow_str, 5),
        "float_20": round(flow_spd, 5),
        "float_37": 0.0,
        "float2_1": list(scrollA),
        "float2_3": list(scrollB),
        "float2_4": list(scrollM),
    }


def relink_exp_fade(t_sec: float, fade_after_f: float, amul: float, rate: float = 60.0) -> float:
    f = t_sec * rate
    if f <= fade_after_f:
        return 1.0
    return float(amul ** (f - fade_after_f))


def env_in_out(u: float, fin: float = 0.08, fout_start: float = 0.55) -> float:
    if u < fin and fin > 0:
        return u / fin
    if u > fout_start:
        return max(0.0, 1.0 - (u - fout_start) / max(1e-5, 1.0 - fout_start))
    return 1.0


def make_frames(life: float, alpha_fn: Callable, thr_fn: Callable, strA_fn: Callable,
                strB_fn: Callable, emis_fn: Callable, color_fn=None, scale_fn=None,
                uv_fn=None, n: int = 14) -> list[dict[str, Any]]:
    out = []
    for i in range(n):
        u = i / (n - 1)
        t = round(u * life, 5)
        col = list(color_fn(u)) if color_fn else [1.0, 1.0, 1.0]
        a = float(np.clip(alpha_fn(u), 0.0, 1.9))
        sc_val = scale_fn(u) if scale_fn else 1.0
        sc_vec = [round(x, 5) for x in sc_val] if isinstance(sc_val, (list, tuple)) else [round(sc_val, 5)] * 3
        uv = list(uv_fn(u)) if uv_fn else [0.0, 0.0]
        out.append({
            "t": t,
            "pos": [0.0, 0.0, 0.0],
            "rotation": [0.0, 0.0, 0.0],
            "parentRotation": [0.0, 0.0, 0.0],
            "scale": sc_vec,
            "color": [round(min(1.9, c), 5) for c in col] + [round(a, 5)],
            "uvOff": [round(uv[0], 5), round(uv[1], 5)],
            "sc": {
                "float_37": round(float(np.clip(thr_fn(u), 0.0, 1.0)), 5),
                "float_3": round(float(max(0.0, strA_fn(u))), 5),
                "float_4": round(float(max(0.0, strB_fn(u))), 5),
                "float_1": round(float(max(0.0, emis_fn(u))), 5),
            },
        })
    return out


def bb_curves(pts) -> list[dict[str, Any]]:
    return [{"u": u, "size": list(sz), "color": list(col), "rotation": [0.0, 0.0, rz]} for u, sz, col, rz in pts]


def normalize_group(g: dict[str, Any], index: int) -> dict[str, Any]:
    g = dict(g)
    g["index"] = index
    prog = g.get("program")
    if prog == "magic_dagger":
        g.setdefault("uvTile", [[1, 1, 0, 0], [1, 1, 0, 0], [1, 1, 0, 0], [1, 1, 0, 0]])
        g.setdefault("alphaRef", [0.0, 0.0])  # g_AlphaRef=[0,0] -> zero Bayer grain!
        g.setdefault("cullBack", False)
    elif prog in ("soft_nolight", "nolight"):
        g.setdefault("uvTile", [[1, 1, 0, 0]])
        g.setdefault("alphaRef", [0.0, 0.0])
        g.setdefault("cullBack", False)
        g.setdefault("diffuseMapColor", [1.0, 1.0, 1.0, 1.0])
        g.setdefault("statics", {"color_0": [1.0, 1.0, 1.0, 1.0], "float_0": 0.001})
    return g


# ---------------- ComponentReplay Plan & ID Reservation Builder ----------------

def build_plan_and_id_requests(
    *,
    task_id: str,
    component_id: str,
    package_id: str,
    isolated_save_ext: str,
    mat_prefix: str,
    probes: list[dict[str, Any]],
    reserved_models: dict[str, tuple[int, int]],  # key -> (modelId, matMemberId)
    reserved_textures: dict[str, int],            # key -> texId
    textures_meta: dict[str, dict[str, Any]],
    fxr_member_base: int,
    reslist_member_base: int,
    bank: str = BANK_DLC01,
    mat_bank: str = MAT_BANK,
    req_prefix: str = "sp",
    purpose: str = "",
    consumers: list[str] | None = None,
) -> tuple[dict[str, Any], dict[str, Any]]:
    """Generate ComponentReplay plan.json and id-request.json cleanly for any skill port."""
    plan = {
        "taskId": task_id,
        "componentId": component_id,
        "packageId": package_id,
        "isolatedSaveExtension": isolated_save_ext,
        "matPrefix": mat_prefix,
        "purpose": purpose,
        "consumers": consumers or ["F6:ManualVfxProbe"],
        "bank": bank,
        "matBank": mat_bank,
        "probes": probes,
        "models": {k: reserved_models[k][0] for k in reserved_models.keys()},
        "textures": {k: reserved_textures[k] for k in textures_meta.keys()},
        "members": [],
    }
    requests: list[dict[str, Any]] = []

    def add_member(folder: str, leaf: str, member_id: int, rtype=None, runtime_id=None, bnk: str = bank):
        root_dir = "material" if bnk == mat_bank else "sfx"
        full_name = "\\".join(["W:", "CL", "data", "Target", "INTERROOT_win64", root_dir, folder, leaf])
        owner = f"MEMBER:{bnk}:{full_name}"
        plan["members"].append({
            "leaf": leaf,
            "name": full_name,
            "memberId": member_id,
            "type": rtype,
            "runtimeId": runtime_id,
            "bank": bnk,
        })
        requests.append({
            "requestId": f"{req_prefix}-member-{bnk.split('/')[0]}-{member_id}",
            "type": "BinderMember",
            "action": "reserve",
            "physicalPath": bnk,
            "definitionOwner": owner,
            "identityKind": "CONTAINER_MEMBER",
            "remappable": False,
            "meaning": leaf,
            "id": member_id,
        })
        if rtype:
            requests.append({
                "requestId": f"{req_prefix}-{rtype}-{runtime_id}",
                "type": rtype,
                "action": "reserve",
                "physicalPath": bnk,
                "definitionOwner": f"FXR:{runtime_id}" if rtype == "FXR" else owner,
                "identityKind": "RUNTIME_ID",
                "remappable": False,
                "meaning": leaf,
                "id": runtime_id,
            })

    for i, p in enumerate(probes):
        mid_fxr = int(p.get("memberId", fxr_member_base + i))
        mid_res = int(p.get("resListMemberId", reslist_member_base + i))
        add_member("effect", f"f{p['id']:09d}.fxr", mid_fxr, "FXR", p["id"], bank)
        add_member("ResourceList", f"f{p['id']:09d}.ffxreslist", mid_res, None, None, bank)

    for mkey, (mid, mat_mid) in reserved_models.items():
        add_member("model", f"s{mid}.flver", 200000 + mid, "SfxModel", mid, bank)
        mleaf = f"{mat_prefix}{mkey}_s{mid}.matbin"
        add_member("sfx", mleaf, mat_mid, None, None, mat_bank)
        requests.append({
            "requestId": f"{req_prefix}-matbin-{mid}",
            "type": "MatbinName",
            "action": "reserve",
            "physicalPath": mat_bank,
            "definitionOwner": f"MEMBER:{mat_bank}:{plan['members'][-1]['name']}",
            "id": mleaf.lower(),
            "remappable": False,
            "meaning": mleaf,
        })

    for tkey, tid in plan["textures"].items():
        suf = "n" if textures_meta[tkey].get("normal") else "a"
        add_member("tex", f"s{tid}_{suf}.tpf", 100000 + tid, "SfxTexture", tid, bank)

    return plan, {"requests": requests, "plannedOwners": []}
