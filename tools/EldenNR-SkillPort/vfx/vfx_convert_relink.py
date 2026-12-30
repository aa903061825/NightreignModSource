"""Universal 1:1 Relink EST -> Nightreign FXR/FLVER/MATBIN/TPF auto-converter.

Reads <WORK>/vfx/vfx.json + exported <WORK>/vfx/preview/data/relink_source_<move>.json.gz
(and optional motion_pair_<move>.json.gz for root3D leap height alignment) and maps every
renderable Relink layer 1:1 to a native Nightreign FXR node using Relink's own raw meshes,
raw textures / unmodified flipbook atlases, and live animation curves.

Outputs:
  - <WORK>/vfx/preview/spec/v1/spec.json + raw PNG textures/atlases under tex/
  - <WORK>/vfx/pack/plan.json + <WORK>/vfx/pack/id-request.json
  - <WORK>/vfx/analysis/r3-converter-report.json (per-layer coverage & gap table)
"""
from __future__ import annotations

import argparse
import base64
import gzip
import hashlib
import json
import math
import re
import sys
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import vfx_lib as vl

FPS = 60.0
DEG2RAD = math.pi / 180.0
RAD2DEG = 180.0 / math.pi
PRE_EXPOSURE = 4.80
NR_EXPOSURE = 5.80
NR_SOFT_GAIN = PRE_EXPOSURE * NR_EXPOSURE  # 27.84
NR_TONEMAP_A = 1.90
ADD_BG_LIN = 0.35
PS_MASK_KINDS = {
    "psmask", "projection_psmask", "psmask_edge", "psmask_edge_mul",
    "psmask_distortion_color", "psmask_edge_distortion_color", "psmask_edge_mul_distortion_color",
}


def source_alpha(value, gamma):
    return value * value + gamma * (value - value * value)


def mask_blend(r):
    part = r.get("native_part_flags") or [0, 0]
    p = (r.get("texture") or {}).get("pixel_parameters") or {}
    if int(part[1]) & 0x10000000:
        return 1, 1.0
    rgb = float(p.get("blend_rgb") or 0.0)
    alpha = float(p.get("blend_alpha") or 0.0)
    return int(p.get("blend_low8") or 0), abs(alpha) if rgb or alpha else 1.0


def mask_combine(base, mask, mode, weight):
    combined = {1: lambda: base * mask, 2: lambda: base + mask,
                3: lambda: base - mask, 4: lambda: base + (mask - base) * mask}
    return base + (combined.get(mode, lambda: mask)() - base) * weight


# ---------------- Math & Tonemap Transfer ----------------

def f32(x: float) -> float:
    return float(np.float32(x))


def clamp(v: float, lo: float = 0.0, hi: float = 1.0) -> float:
    return lo if v < lo else (hi if v > hi else v)


def relink_hable(x: float) -> float:
    """Exact Relink Hable Filmic tonemap (relink_render_pipeline.js lines 37-41, exposure=1.0)."""
    x = max(0.0, float(x))
    num = x * (0.15 * x + 0.05) + 0.004
    den = x * (0.15 * x + 0.50) + 0.060
    return max(0.0, (num / den - 0.06666667) * 1.37906425)


def nr_reinhard_inv(L: float) -> float:
    """Inverse of Nightreign ReinhardEx R(y) = y^1.9 / (y^1.9 + 1) -> y = sceneRT * 5.80."""
    L = clamp(L, 0.0, 0.994)
    if L <= 1e-7:
        return 0.0
    return (L / (1.0 - L)) ** (1.0 / NR_TONEMAP_A)


_ADD_BG_Y = nr_reinhard_inv(relink_hable(ADD_BG_LIN))
_Y_AT_4_ALPHA = nr_reinhard_inv(relink_hable(4.0))
_Y_AT_4_ADD = max(0.0, nr_reinhard_inv(relink_hable(ADD_BG_LIN + 4.0)) - _ADD_BG_Y)


def relink_to_nr_y(x: float, blend: str = "alpha", max_cap: float = 65.0) -> float:
    """Convert Relink linear scene radiance x into NR post-exposure linear y = sceneRT * 5.80.
    Uses exact Hable->ReinhardEx^-1 match for x <= 4.0, and smooth monotonic power continuation
    above x = 4.0 so high HDR ratios preserve hue instead of clamping to white."""
    x = max(0.0, float(x))
    if x <= 1e-6:
        return 0.0
    if x <= 4.0:
        if blend == "add":
            y_tot = nr_reinhard_inv(relink_hable(ADD_BG_LIN + x))
            return max(0.0, y_tot - _ADD_BG_Y)
        return nr_reinhard_inv(relink_hable(x))
    y4 = _Y_AT_4_ADD if blend == "add" else _Y_AT_4_ALPHA
    return min(max_cap, y4 * ((x / 4.0) ** 0.65))


def relink_rgb_to_nr_y(rgb_rl: list[float], radiance: float, blend: str = "alpha", max_cap: float = 32.0) -> list[float]:
    """Chromaticity-preserving 3-channel Relink -> NR HDR radiance transfer.
    Prevents high-HDR blue/violet/magenta layers (e.g. [1, 1.5, 100] or [20, 45, 200]) from
    having their minor R/G channels pushed above ReinhardEx white-point and bleaching to cyan-white."""
    rad = max(1e-6, float(radiance))
    xs = [max(0.0, float(c)) * rad for c in rgb_rl]
    peak_x = max(xs)
    if peak_x <= 1e-6:
        return [0.0, 0.0, 0.0]
    if peak_x <= 4.0:
        return [relink_to_nr_y(x, blend, max_cap) / rad for x in xs]
    y_max = relink_to_nr_y(peak_x, blend, max_cap)
    return [(y_max * (x / peak_x)) / rad for x in xs]


def mat4_identity() -> np.ndarray:
    return np.eye(4, dtype=np.float64)


def mat4_compose(pos, rot_mat3, scale) -> np.ndarray:
    M = np.eye(4, dtype=np.float64)
    M[:3, :3] = rot_mat3 @ np.diag(np.asarray(scale, dtype=np.float64))
    M[:3, 3] = np.asarray(pos, dtype=np.float64)
    return M


def euler_zyx_rad(rad3) -> np.ndarray:
    rx, ry, rz = float(rad3[0]), float(rad3[1]), float(rad3[2])
    cx, sx = math.cos(rx), math.sin(rx)
    cy, sy = math.cos(ry), math.sin(ry)
    cz, sz = math.cos(rz), math.sin(rz)
    Rx = np.array([[1.0, 0.0, 0.0], [0.0, cx, -sx], [0.0, sx, cx]])
    Ry = np.array([[cy, 0.0, sy], [0.0, 1.0, 0.0], [-sy, 0.0, cy]])
    Rz = np.array([[cz, -sz, 0.0], [sz, cz, 0.0], [0.0, 0.0, 1.0]])
    return Rz @ Ry @ Rx


def mat4_decompose(M: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Decompose 4x4 affine matrix (with positive scale) into (pos, R3, scale3)."""
    pos = M[:3, 3].copy()
    sx = float(np.linalg.norm(M[:3, 0]))
    sy = float(np.linalg.norm(M[:3, 1]))
    sz = float(np.linalg.norm(M[:3, 2]))
    R = np.eye(3, dtype=np.float64)
    if sx > 1e-9:
        R[:, 0] = M[:3, 0] / sx
    if sy > 1e-9:
        R[:, 1] = M[:3, 1] / sy
    if sz > 1e-9:
        R[:, 2] = M[:3, 2] / sz
    if np.linalg.det(R) < 0:
        sx = -sx
        R[:, 0] = -R[:, 0]
    return pos, R, np.array([sx, sy, sz], dtype=np.float64)


def unwrap_euler_series(eulers_deg: list[list[float]]) -> list[list[float]]:
    """Unwrap consecutive YXZ Euler angles (including +-90 deg X gimbal reflection twins)
    so NodeSpin linear keyframe interpolation never tumbles by 180 deg."""
    if not eulers_deg:
        return []
    out = [list(eulers_deg[0])]

    def _near(cand: list[float], prev: list[float]) -> list[float]:
        res = []
        for i in range(3):
            a = float(cand[i])
            while a - prev[i] > 180.0:
                a -= 360.0
            while a - prev[i] < -180.0:
                a += 360.0
            res.append(a)
        return res

    for cur in eulers_deg[1:]:
        prev = out[-1]
        c1 = _near(cur, prev)
        # Equivalent YXZ Euler representation: (180 - x, y + 180, z + 180)
        c2 = _near([180.0 - float(cur[0]), float(cur[1]) + 180.0, float(cur[2]) + 180.0], prev)
        d1 = sum((c1[i] - prev[i]) ** 2 for i in range(3))
        d2 = sum((c2[i] - prev[i]) ** 2 for i in range(3))
        out.append(c2 if d2 + 1e-6 < d1 else c1)
    return out


def initial_native_sine(defn: dict[str, Any], rng: NativeRandom) -> dict[str, Any]:
    fl = int(defn.get("flags_u32") or 0) & 0xFFFFFFFF
    axes = defn.get("axes") or []
    corr = None
    if (fl & 0x80000000) and len(axes) > 0:
        corr = f32(rng.signed() * float(axes[0].get("start_range") or 0.0))
    elif (fl & 0x40000000) and len(axes) > 1:
        corr = f32(rng.signed() * float(axes[1].get("start_range") or 0.0))
    out_axes = []
    for idx, ax in enumerate(axes):
        delta = f32(rng.signed() * float(ax.get("start_range") or 0.0)) if corr is None else corr
        cyc = float(ax.get("cycle") or 0.0)
        omega = f32(6.2831854820251465 / cyc) if abs(cyc) > 0.009999999776482582 else 0.0
        ph = f32((float(ax.get("start") or 0.0) + delta) * omega)
        if (idx == 0 if (fl & 0x80000000) else ((fl & 0x40000000) and idx == 1)):
            ph = f32(ph + 1.5707963705062866)
        out_axes.append({
            "phase": ph,
            "omega": omega,
            "cycle_add": f32(float(ax.get("cycle_add") or 0.0) * 0.009999999776482582),
            "amplitude": float(ax.get("range") or 0.0),
            "amplitude_add": f32(float(ax.get("range_add") or 0.0) * 0.009999999776482582),
            "damping": clamp(float(ax.get("range_multiplier", 1.0)), 0.0, 2.0),
        })
    return {"flags": fl, "axes": out_axes}


def sample_native_sine(initial: dict[str, Any] | None, frame: float, native_step: float = 1.0, skip_first: bool = True) -> list[float]:
    if not initial or not initial.get("axes"):
        return [0.0, 0.0, 0.0]
    axes = [dict(a) for a in initial["axes"]]
    end = max(0.0, float(frame))
    step = abs(float(native_step)) or 1.0
    tau = 6.2831854820251465
    age = 0.0
    while age < end - 1e-6:
        dt = min(step, end - age)
        after = age + dt
        if not skip_first or age != 0.0:
            for ax in axes:
                ax["phase"] = (ax["phase"] + ax["omega"] * dt) % tau
                ax["omega"] += ax["cycle_add"] * dt
                damp = ax["damping"] if abs(dt - 1.0) <= 1e-6 else (ax["damping"] ** max(dt, 1e-7))
                ax["amplitude"] = (ax["amplitude"] + ax["amplitude_add"] * dt) * damp
        age = after
    out = [math.sin(ax["phase"]) * ax["amplitude"] for ax in axes]
    while len(out) < 3:
        out.append(0.0)
    return out[:3]


def init_ribbon_plan(plan: dict[str, Any], rng: NativeRandom) -> dict[str, Any]:
    p = [float(x) for x in (plan.get("parameters") or [0.0] * 20)]
    c = plan.get("constants") or {}
    centi = float(c.get("centi", 0.01))
    dcenti = float(c.get("double_centi", 0.02))
    gsc = float(c.get("growth_scale", 0.002))
    uvsc = float(c.get("uv_scale", 0.001))
    rest = p[1] * dcenti + (p[7] * dcenti) * rng.signed()
    growth = p[6] * gsc + (p[8] * gsc) * rng.signed()
    uv_raw = [
        p[10] + rng.signed() * p[14],
        p[11] + rng.signed() * p[15],
        (p[12] * uvsc) + (p[16] * uvsc) * rng.signed(),
        (p[13] * uvsc) + (p[17] * uvsc) * rng.signed(),
    ]
    w_sc = float(plan.get("width_scale", 1.0))
    l_sc = float(plan.get("length_scale", 1.0))
    uv = [uv_raw[1], uv_raw[0], w_sc, l_sc]
    uv2 = [0.0, 0.0, w_sc, l_sc]
    uvm = int(plan.get("uv_mode") or 0)
    if uvm == 1:
        uv2[2:] = [1.0, 1.0]
    elif uvm == 2:
        uv[2:] = [1.0, 1.0]
    return {
        "rest": rest,
        "growth": growth,
        "uv": uv,
        "uv2": uv2,
        "uv_velocity": [uv_raw[3], uv_raw[2]],
        "stiffness": p[0] * centi,
        "damping": clamp(1.0 - p[2] * dcenti, 0.0, 2.0),
        "gravity": [p[3] * centi, p[4] * centi, p[5] * centi],
    }

class NativeRandom:
    """Exact LCG from relink_effect.js line 5."""

    def __init__(self, seed: int = 0):
        self.state = int(seed) & 0xFFFFFFFF

    def raw24(self) -> int:
        self.state = (self.state * 1664525 + 1013904223) & 0xFFFFFFFF
        return self.state >> 8

    def signed(self) -> float:
        q = self.raw24()
        return f32(1.0 - f32(q * 1.1920930376163597e-7))

    def unit(self) -> float:
        q = self.raw24()
        return f32(1.0 + f32(q * -5.960465188081798e-8))


def native_position(m: dict[str, Any], rng: NativeRandom) -> list[float]:
    rng_v = m.get("position_range_raw") or [0.0, 0.0, 0.0]
    base = m.get("position_raw") or [0.0, 0.0, 0.0]
    mode = int(m.get("position_distribution") or 0)

    def angle() -> float:
        return f32(6.2831854820251465 + f32(rng.raw24() * -3.7450709555741923e-7))

    if mode in (1, 7):
        a = angle()
        rad = f32(math.sqrt(max(0.0, rng.unit()))) if mode == 1 else 1.0
        y = rng.signed()
        p = [f32(math.sin(a) * rng_v[0] * rad), f32(y * rng_v[1]), f32(math.cos(a) * rng_v[2] * rad)]
    elif mode in (2, 5):
        a, b = angle(), angle()
        rad = f32(math.sqrt(max(0.0, rng.unit()))) if mode == 2 else 1.0
        rc = f32(rad * math.cos(b))
        p = [f32(math.sin(a) * rng_v[0] * rc), f32(math.sin(b) * rng_v[1] * rad), f32(math.cos(a) * rng_v[2] * rc)]
    elif mode in (3, 6):
        a = angle()
        rad = f32(math.sqrt(max(0.0, rng.unit())))
        t = rng.unit()
        sq = f32(t * t)
        fac = f32((1.0 - sq) * rad)
        y = f32(2.0 * rng_v[1] * (sq - 0.5)) if mode == 3 else f32(rng_v[1] * ((sq - 0.5) * 2.0) - rng_v[1])
        p = [f32(math.sin(a) * rng_v[0] * fac), y, f32(math.cos(a) * rng_v[2] * fac)]
    elif mode == 4:
        q = rng.raw24()
        rad = f32(math.sqrt(max(0.0, rng.unit())))
        t = rng.unit()
        if rng_v[1] != 0:
            t = f32(1.0 + ((rng_v[2] - rng_v[1]) - t * rng_v[2]) / rng_v[1])
        a = f32(6.2831854820251465 + q * -3.7450709555741923e-7)
        radial = f32(rad * rng_v[0] * (1.0 - t))
        p = [f32(radial * math.sin(a)), f32(2.0 * rng_v[1] * (t - 0.5)), f32(radial * math.cos(a))]
    elif mode == 8:
        a = angle()
        rad = f32(rng_v[0] + rng.signed() * rng_v[2])
        y = f32(rng.signed() * rng_v[1])
        p = [f32(rad * math.sin(a)), y, f32(rad * math.cos(a))]
    elif mode == 9:
        q, y = rng.unit(), rng.signed()
        a = f32(rng_v[2] * 0.01745329238474369 * q)
        rad = f32(rng_v[0] + y * rng_v[1])
        p = [f32(rad * math.sin(a)), 0.0, f32(rad * math.cos(a))]
    elif mode == 10:
        a = f32(rng_v[2] * 0.01745329238474369 * rng.unit())
        y = rng.signed()
        p = [f32(math.sin(a) * rng_v[0]), f32(y * rng_v[1]), f32(math.cos(a) * rng_v[0])]
    elif mode == 11:
        a = f32(rng_v[2] * 0.01745329238474369 * rng.unit())
        rad = f32(rng_v[0] + rng.signed() * rng_v[1])
        y = f32(rng.signed() * rng_v[1])
        p = [f32(rad * math.sin(a)), y, f32(rad * math.cos(a))]
    elif mode == 12:
        a = angle()
        b = f32(3.1415927410125732 + rng.raw24() * -1.8725354777870962e-7)
        c = math.cos(b)
        p = [f32(math.sin(a) * rng_v[0] * c), f32(math.sin(b) * rng_v[1]), f32(math.cos(a) * rng_v[2] * c)]
    else:
        p = [f32(rng.signed() * v) for v in rng_v]
    return [f32(base[i] + p[i]) for i in range(3)]


def rotate_vec_yz(vec: list[float], y: float, z: float) -> list[float]:
    sy, cy = math.sin(y), math.cos(y)
    sz, cz = math.sin(z), math.cos(z)
    cols = [[cy * cz, sz, -sy * cz], [-cy * sz, cz, sy * sz], [sy, 0.0, cy]]
    return [f32(vec[0] * cols[0][i] + vec[1] * cols[1][i] + vec[2] * cols[2][i]) for i in range(3)]


def sample_native_speed(src: dict[str, Any], rng: NativeRandom) -> list[float]:
    spd = src.get("speed_raw") or [0.0, 0.0, 0.0]
    srng = src.get("speed_range_raw") or [0.0, 0.0, 0.0]
    flags = int(src.get("flags_u32") or 0)
    if not (flags & 0x20000):
        return [f32(spd[i] + rng.signed() * srng[i]) for i in range(3)]
    mag = f32(spd[0] + rng.signed() * srng[0])
    ang = [f32(17.453292846679688 * srng[i] * rng.signed()) for i in (1, 2)]
    v = rotate_vec_yz([mag, 0.0, 0.0], ang[0], ang[1])
    return rotate_vec_yz(v, f32(spd[1] * 17.453292846679688), f32(spd[2] * 17.453292846679688))


def tex_anim_init(defn: dict[str, Any], rng: NativeRandom, uv_init_override: bool | None = None) -> dict[str, Any]:
    total = int(defn.get("frame_count") or 1)
    cur = int(defn.get("first_frame") or 0)
    rsr = int(defn.get("random_start_range") or 0)
    if rsr:
        cur = (cur + int((rsr + 1) * 0.9990000128746033 * rng.unit())) & 65535
    cur = min(cur, max(0, total - 1))
    spd = f32(defn.get("speed_frames_per_native_frame") or 0.0)
    if defn.get("random_speed_range"):
        spd = f32(spd + f32(defn["random_speed_range"]) * rng.unit())
    uv_init = defn.get("uv_init", True) if uv_init_override is None else uv_init_override
    if uv_init is False:
        vel = [0.0, 0.0]
        off = [0.0, 0.0]
        roll = 0.0
    else:
        ss = defn.get("scroll_source") or [0.0, 0.0]
        sr = defn.get("scroll_range_source") or [0.0, 0.0]
        oo = defn.get("offset") or [0.0, 0.0]
        orng = defn.get("offset_range") or [0.0, 0.0]
        vel = [f32((ss[i] + rng.signed() * sr[i]) * 0.0010000000474974513) for i in range(2)]
        off = [f32(oo[i] + rng.signed() * orng[i]) for i in range(2)]
        roll = f32((float(defn.get("roll_degrees") or 0.0) * 0.011111111380159855) % 4.0)
    return {
        "def": defn,
        "current": cur,
        "position": float(cur),
        "speed": spd,
        "velocity": vel,
        "offset": off,
        "roll": roll,
        "delay": float(defn.get("scroll_damping_delay_frames") or 0.0),
        "active": any(abs(x) > 2**-23 for x in vel),
        "frameActive": (int(defn.get("first_frame") or 0) != int(defn.get("last_frame") or 0)) and abs(spd) > 2**-23,
        "ending": False,
        "endProgress": 0.0,
        "alive": True,
    }


def tex_anim_sample(initial: dict[str, Any], frame: float, native_step: float = 1.0) -> dict[str, Any]:
    s = dict(initial)
    s["velocity"] = list(initial["velocity"])
    s["offset"] = list(initial["offset"])
    d = s["def"]
    end = max(0.0, float(frame))
    step = abs(float(native_step)) or 1.0
    eps = 2**-23
    age = 0.0
    while age < end - 1e-6:
        dt = min(step, end - age)
        after = age + dt
        if age != 0.0 and s["alive"]:
            # frameStep
            if s["frameActive"] and after > float(d.get("start_delay_frames") or 0.0):
                add = dt * s["speed"]
                s["position"] += add
                if s["ending"]:
                    s["endProgress"] += add
                cur_ov = None
                lf = int(d.get("last_frame") or 0)
                fc = int(d.get("frame_count") or 1)
                if s["position"] >= lf + 1 or s["position"] >= fc:
                    last = lf if lf else fc - 1
                    eb = d.get("end_behavior", "die")
                    if eb == "hold":
                        s["position"] = float(last)
                    elif eb == "loop":
                        s["position"] = float(min(fc - 1, int(d.get("first_frame") or 0)))
                    else:
                        prev = s["current"]
                        s["position"] = float(last)
                        cur_ov = last
                        if not s["ending"]:
                            if prev == lf:
                                s["alive"] = False
                            else:
                                s["ending"] = True
                                s["endProgress"] = 0.0
                s["current"] = cur_ov if cur_ov is not None else (int(s["position"]) & 65535)
                if s["ending"] and s["endProgress"] >= 1.0:
                    s["alive"] = False
            # uvStep
            if s["active"]:
                if s["delay"] > 0.0:
                    s["delay"] -= dt
                else:
                    damp = float(d.get("scroll_damping", 1.0))
                    mult = damp if abs(dt - 1.0) <= eps else (damp ** max(dt, eps))
                    s["velocity"] = [v * mult for v in s["velocity"]]
                    if all(abs(v) <= eps for v in s["velocity"]):
                        s["active"] = False
                if s["active"]:
                    s["offset"] = [s["offset"][i] + s["velocity"][i] * dt for i in range(2)]
        age = after
    return {
        "frame_index": s["current"],
        "offset": s["offset"],
        "scale": list(d.get("scale") or [1.0, 1.0]),
        "roll": s["roll"],
        "alive": s["alive"],
        "sampler": d.get("sampler") or {"wrap_s": 0, "wrap_t": 0},
    }


def sampled_move(src: dict[str, Any] | None, rng: NativeRandom, sine=None, pos_draws=None) -> dict[str, Any] | None:
    if not src:
        return src
    m = dict(src)
    def rval(val, delta):
        return f32(float(val or 0.0) + rng.signed() * float(delta or 0.0))
    if pos_draws is not None:
        for _ in range(int(pos_draws)):
            rng.raw24()
        m["position_raw"] = [0.0, 0.0, 0.0]
    else:
        m["position_raw"] = native_position(src, rng)
    if (int(src.get("flags_u32") or 0) & 0x01000000) and src.get("position_sine"):
        m["sampled_position_sine"] = initial_native_sine(src["position_sine"], rng)
    m["speed_raw"] = sample_native_speed(src, rng)
    corr = rng.signed()
    ss = src.get("secondary_speed_raw") or [0.0, 0.0, 0.0]
    sr = src.get("secondary_speed_range_raw") or [0.0, 0.0, 0.0]
    m["secondary_speed_raw"] = [f32(ss[i] + corr * sr[i]) for i in range(3)]
    m["width_raw"] = rval(src.get("width_raw", 1.0), src.get("width_range_raw", 0.0))
    m["height_raw"] = rval(src.get("height_raw", 1.0), src.get("height_range_raw", 0.0))
    m["size_shared_initial"] = rval(src.get("size_shared_initial", 1.0), src.get("size_shared_range", 0.0))
    m["depth_raw"] = rval(src.get("depth_raw", src.get("width_raw", 1.0)), src.get("depth_range_raw", 0.0))
    if not src.get("size_animation_type_raw"):
        sa = src.get("size_add") or [0.0, 0.0]
        sar = src.get("size_add_range") or [0.0, 0.0]
        srs = float(src.get("size_random_strength") or 0.0)
        m["size_add"] = [f32(sa[i] + rng.unit() * sar[i] * srs) for i in range(2)]
        m["depth_add"] = f32((src.get("depth_add") or 0.0) + rng.unit() * (src.get("depth_add_range") or 0.0) * srs)
    if sine:
        axes = []
        for a in sine.get("axes") or []:
            na = dict(a)
            na["start"] = float(a.get("start") or 0.0) + rng.signed() * float(a.get("start_range") or 0.0)
            axes.append(na)
        m["sampled_sine"] = {**sine, "axes": axes}
    for fld, spr in (("rotation_raw", "rotation_range_raw"), ("rotation_speed_raw", "rotation_speed_range_raw")):
        arr = src.get(fld) or [0.0, 0.0, 0.0]
        sarr = src.get(spr) or [0.0, 0.0, 0.0]
        m[fld] = [rval(arr[i], sarr[i]) for i in range(3)]
    if (int(src.get("flags_u32") or 0) & 0x00800000) and src.get("rotation_sine"):
        m["sampled_rotation_sine"] = initial_native_sine(src["rotation_sine"], rng)
    rgba = src.get("rgba") or [1.0, 1.0, 1.0, 1.0]
    rgba_r = src.get("rgba_range") or [0.0, 0.0, 0.0, 0.0]
    m["rgba"] = [rval(rgba[i], rgba_r[i]) for i in range(4)]
    if int(src.get("color_animation_type_raw") or 0) == 0:
        am = float(src.get("alpha_multiplier", 1.0))
        amr = float(src.get("alpha_multiplier_range") or 0.0)
        m["alpha_multiplier"] = clamp(f32(am - rng.unit() * amr), 0.0, 2.0)
    elif src.get("color_keys"):
        k = dict(src["color_keys"])
        k["period_base_frames"] = k.get("period_frames", 0.0)
        k["start_frame"] = f32(float(k.get("random_start_raw") or 0.0) * 0.01 * rng.unit()) if k.get("random_start_raw") else 0.0
        k["period_frames"] = f32(float(k.get("period_frames") or 0.0) + float(k.get("random_period_raw") or 0.0) * rng.unit())
        m["color_keys"] = k
    return m


def sampled_renderer(base: dict[str, Any], seed: int | NativeRandom) -> dict[str, Any]:
    if not base.get("random_parameters"):
        r = dict(base)
        r["texture_initial"] = {}
        for ch, setting in (base.get("texture_settings") or {}).items():
            if setting:
                r["texture_initial"][ch] = tex_anim_init(setting, NativeRandom(0))
        return r
    r = dict(base)
    rng = seed if isinstance(seed, NativeRandom) else NativeRandom(seed)
    r["life_frames"] = max(0.0, f32(float(base.get("life_frames") or 0.0) + rng.signed() * float(base.get("life_range_frames") or 0.0)))
    pos_draws = (base.get("fixed_plan") or {}).get("common_position_random_draws")
    r["move"] = sampled_move(base.get("move"), rng, base.get("size_sine"), pos_draws)
    r["emitter_move"] = base.get("emitter_move")
    if r["move"]:
        r["rgba"] = r["move"]["rgba"]
        r["color_keys"] = r["move"].get("color_keys") or r.get("color_keys")
        r["alpha_multiplier"] = r["move"].get("alpha_multiplier", r.get("alpha_multiplier", 1.0))
        r["width"] = r["move"]["width_raw"]
        r["height"] = r["move"]["height_raw"]
        r["depth"] = r["move"]["depth_raw"]
        r["size_shared_initial"] = r["move"]["size_shared_initial"]
        r["size_add"] = r["move"].get("size_add", r.get("size_add"))
        r["depth_add"] = r["move"].get("depth_add", r.get("depth_add"))
        r["size_sine"] = r["move"].get("sampled_sine") or base.get("size_sine")
    ni = base.get("native_init")
    if ni:
        flags = list(base.get("native_part_flags") or [0, 0])
        for src_b, out_b in ((0x20000, 0x80000), (0x10000, 0x40000)):
            if flags[0] & src_b:
                if rng.signed() < 0:
                    flags[0] |= out_b
                else:
                    flags[0] &= ~out_b
        r["native_part_flags"] = flags
        rng.raw24()
    r["texture_initial"] = {}
    tcs = (ni or {}).get("texture_channel_sources") or {}
    tsets = base.get("texture_settings") or {}
    for ch in ("color", "mask", "normal"):
        src_mode = tcs.get(ch)
        if src_mode == "skipped":
            continue
        setting = tsets.get(ch)
        if setting:
            r["texture_initial"][ch] = tex_anim_init(setting, rng, False if src_mode == "legacy" else None)
        elif src_mode == "module":
            for _ in range(4):
                rng.signed()
    if ni:
        rng.raw24()
    if (base.get("call") or {}).get("initial_random_draws"):
        for _ in range(int(base["call"]["initial_random_draws"])):
            rng.raw24()
    if base.get("ribbon_plan"):
        r["ribbon_initial"] = init_ribbon_plan(base["ribbon_plan"], rng)
    r["preview_seed"] = None if isinstance(seed, NativeRandom) else (int(seed) & 0xFFFFFFFF)
    r["random_state"] = rng.state
    return r


def create_emission_rows(r: dict[str, Any], until_frame: float, seed: int = 0, max_rows: int = 48) -> list[dict[str, Any]]:
    em = r.get("emission")
    if not em:
        cnt = max(1, int(r.get("count") or 1))
        return [{"frame": 0.0, "ordinal": i, "sample": sampled_renderer(r, (seed + i) & 0xFFFFFFFF), "euler": [0.0, 0.0, 0.0], "lineOffset": [0.0, 0.0, 0.0]} for i in range(min(cnt, max_rows))]
    init_seed = int(r.get("emitter_seed_raw") or seed) & 0xFFFFFFFF
    rng = NativeRandom(init_seed)
    em_move = sampled_move(r.get("emitter_move"), rng)
    life = float(em.get("emission_life_frames") or 0.0)
    stored = life + 1.0 if life else 0.0
    shape = r.get("emitter_shape") or {}
    em_cls = int(em.get("emitter_class") or 0)
    s_axis = int(shape.get("axis") or 0)
    s_arc = float(shape["arc_degrees"]) * DEG2RAD if shape.get("arc_degrees") else 6.2831854820251465
    s_start = float(shape.get("start_degrees") or 0.0) * DEG2RAD
    s_line = float(shape.get("line_spacing") or 0.0)
    if em_cls == 3 and shape.get("random_start_degrees"):
        rng.raw24()
    end = min(until_frame, life) if life > 0 else until_frame
    rows = []
    age = 0.0
    pseed = init_seed
    batch = 0
    while age <= end + 1e-5 and len(rows) < max_rows and batch < 500:
        q = rng.unit()
        period = f32((float(em.get("period_base_frames") or 0.0) + 0.9999989867210388 + q * float(em.get("period_random_range") or 0.0)) * float(em.get("period_multiplier") or 1.0))
        if stored > 0 and em.get("period_lifetime_delta"):
            period = max(1.0, f32(period + float(em["period_lifetime_delta"]) * age / stored))
        cnt = int(em.get("count") or 1) + int(rng.unit() * float(em.get("count_random_delta") or 0.0))
        if stored > 0 and em.get("count_lifetime_delta"):
            cnt = max(1, cnt + int(float(em["count_lifetime_delta"]) * age / stored))
        cnt = max(1, cnt)
        for j in range(cnt):
            if len(rows) >= max_rows:
                break
            rng.raw24()
            pseed = (pseed + (rng.state >> 16)) & 0xFFFFFFFF
            euler = [0.0, 0.0, 0.0]
            line_off = [0.0, 0.0, 0.0]
            if em_cls == 1:
                if s_axis == 3:
                    euler = [f32(6.2831854820251465 - rng.raw24() * 3.7450709555741923e-7) for _ in range(3)][::-1]
                elif s_axis < 3:
                    euler[[1, 2, 0][s_axis]] = f32((j * s_arc) / cnt + s_start)
            if em_cls == 2 and s_axis < 3:
                line_off[[1, 2, 0][s_axis]] = f32(j * s_line)
            sample = sampled_renderer(r, pseed)
            if em_cls == 3 and s_axis < 3:
                rot_add = [0.0, 0.0, 0.0]
                rot_add[s_axis] = f32((j * s_arc) / cnt + s_start)
                if sample.get("move"):
                    sample["move"] = {**sample["move"], "rotation_add_radians": rot_add}
            sample["emitter_move"] = em_move
            rows.append({
                "frame": age,
                "batch": batch,
                "ordinal": j,
                "sample": sample,
                "euler": euler,
                "lineOffset": line_off,
                "particle_seed": pseed,
            })
        age = f32(age + f32(period + 0.0001))
        batch += 1
    return rows


def motion_sample(m: dict[str, Any] | None, frame: float, native_step: float = 1.0, skip_first: bool = True) -> tuple[list[float], list[float]]:
    if not m:
        return [0.0, 0.0, 0.0], [0.0, 0.0, 0.0]
    rad = 0.01745329238474369
    p = [float(x) for x in (m.get("position_raw") or [0.0, 0.0, 0.0])]
    radd = m.get("rotation_add_radians") or [0.0, 0.0, 0.0]
    rot = [float(x) * rad + float(radd[i]) for i, x in enumerate(m.get("rotation_raw") or [0.0, 0.0, 0.0])]
    v = [float(x) for x in (m.get("speed_raw") or [0.0, 0.0, 0.0])]
    rv = [float(x) * rad for x in (m.get("rotation_speed_raw") or [0.0, 0.0, 0.0])]
    a = [float(x) for x in (m.get("acceleration_raw") or [0.0, 0.0, 0.0])]
    sv = [float(x) for x in (m.get("secondary_speed_raw") or [0.0, 0.0, 0.0])]
    flags = int(m.get("flags_u32") or 0)
    end = max(0.0, float(frame))
    step = abs(float(native_step)) or 1.0
    smul = float(m.get("speed_multiplier_raw", 1.0))
    amul = float(m.get("acceleration_multiplier", 1.0))
    rmul = float(m.get("rotation_speed_multiplier_raw", 1.0))
    astart = float(m.get("acceleration_start_frame") or 0.0)
    age = 0.0
    while age < end - 1e-6:
        dt = min(step, end - age)
        after = age + dt
        if not skip_first or age != 0.0:
            if flags & 0x20000000:
                damp = smul if abs(dt - 1.0) <= 1e-6 else (smul ** max(dt, 1e-7))
                acc = (amul if abs(dt - 1.0) <= 1e-6 else (amul ** max(dt, 1e-7))) * dt
                do_acc = max(after + 1.0, 1e-4) >= astart
                for i in range(3):
                    v[i] *= damp
                    if flags & 0x1000:
                        sv[i] *= damp
                    if do_acc:
                        v[i] += a[i] * acc
                    p[i] += v[i] * dt
                if do_acc and (flags & 0x40000):
                    src_sv = m.get("secondary_speed_raw") or [0.0, 0.0, 0.0]
                    for i in range(3):
                        sv[i] += float(src_sv[i]) * (acc if (flags & 0x1000) else dt)
                for i in range(3):
                    p[i] += sv[i] * dt
            if flags & 0x10000000:
                rdamp = rmul if abs(dt - 1.0) <= 1e-6 else (rmul ** max(dt, 1e-7))
                for i in range(3):
                    rv[i] *= rdamp
                    rot[i] += rv[i] * dt
        age = after
    ps_off = sample_native_sine(m.get("sampled_position_sine"), frame, native_step, skip_first)
    rs_off = sample_native_sine(m.get("sampled_rotation_sine"), frame, native_step, skip_first)
    p = [p[i] + ps_off[i] for i in range(3)]
    rot = [rot[i] + rs_off[i] * rad for i in range(3)]
    return p, rot


def native_sum(initial: float, mult: float | None, frame: float) -> float:
    n = int(math.floor(max(0.0, frame)))
    frac = max(0.0, frame) - n
    m = max(0.0, 1.0 if mult is None else float(mult))
    s = float(n) if abs(m - 1.0) < 1e-10 else (m * (1.0 - m ** n) / (1.0 - m))
    return float(initial) * (s + ((m ** (n + frac)) * frac if frac else 0.0))


def size_sample(r: dict[str, Any], frame: float) -> list[float]:
    w = float(r.get("width", 1.0))
    h = float(r.get("height", 1.0))
    d = float(r.get("depth", w))
    mv = r.get("move") or {}
    flags = int(mv.get("flags_u32") or 0)
    smode = int(r.get("size_mode") or 0)
    if flags & 0x08000000:
        if smode == 0:
            sa = r.get("size_add") or [0.0, 0.0]
            sm = r.get("size_multiplier") or [1.0, 1.0]
            w += native_sum(sa[0], sm[0], frame)
            h += native_sum(sa[1], sm[1], frame)
            d += native_sum(r.get("depth_add") or 0.0, r.get("depth_multiplier"), frame)
        else:
            k = r.get("size_keys") or {}
            per = float((k.get("period_independent") if smode == 2 else k.get("period_uniform")) or r.get("life_frames") or 0.0)
            if per > 0:
                kfl = int((k.get("flags_independent") if smode == 2 else k.get("flags_uniform")) or 0)
                age = (frame % per) if (kfl & 0x80000000) else min(per, frame)
                times = [float(x) * per for x in k["times"]]
                def interp5(vals):
                    if age <= times[0]:
                        return float(vals[0])
                    for i in range(1, 5):
                        if age <= times[i]:
                            span = times[i] - times[i - 1]
                            t = 0.0 if span == 0 else (age - times[i - 1]) / span
                            return float(vals[i - 1]) + (float(vals[i]) - float(vals[i - 1])) * t
                    return float(vals[4])
                w *= interp5(k["width_values"])
                h *= interp5(k["height_values"] if smode == 2 else k["width_values"])
    if not r.get("uniform_size"):
        sh = float(r.get("size_shared_initial", 1.0)) + (native_sum(r.get("size_add_shared") or 0.0, r.get("size_multiplier_shared"), frame) if smode == 0 else 0.0)
        w *= sh
        h *= sh
        d *= sh
    if r.get("size_sine"):
        ss = r["size_sine"]
        axes = ss.get("axes") or []
        sfl = int(ss.get("flags_u32") or 0)
        def s_axis(i):
            if i >= len(axes) or not axes[i]:
                return 0.0
            ax = axes[i]
            n = int(math.floor(frame))
            frac = frame - n
            cyc = float(ax.get("cycle") or 0.0)
            omega = (math.pi * 2.0 / cyc) if abs(cyc) >= 0.01 else 0.0
            ph = float(ax.get("start") or 0.0) * omega + omega * frame + float(ax.get("cycle_add") or 0.0) * 0.01 * (n * (n - 1) / 2.0 + n * frac)
            if i == 0 and (sfl & 0x80000000):
                ph += math.pi / 2.0
            if i == 1 and (sfl & 0x40000000):
                ph += math.pi / 2.0
            mm = clamp(float(ax.get("range_multiplier", 1.0)), 0.0, 2.0)
            radd = float(ax.get("range_add") or 0.0) * 0.01
            amp = (float(ax.get("range") or 0.0) * (mm ** n) + native_sum(radd, mm, n) + radd * frac) * (mm ** frac)
            return math.sin(ph) * amp
        w *= 1.0 + s_axis(0)
        h *= 1.0 + s_axis(1)
        d *= 1.0 + s_axis(2)
    if r.get("uniform_size"):
        h = d = w
    return [max(0.0, w), max(0.0, h), max(0.0, d)]


def key_color(r: dict[str, Any], frame: float) -> list[float]:
    base = [float(x) for x in (r.get("rgba") or [1.0, 1.0, 1.0, 1.0])]
    k = r.get("color_keys")
    fade = float(r.get("color_fade_in_frames") or 0.0)
    cmode = int(r.get("color_mode") or 0)
    if cmode == 0:
        out = list(base)
        cf = max(0.0, frame - fade - float(r.get("color_multiplier_start_frame") or 0.0))
        af = max(0.0, frame - fade - float(r.get("color_fade_out_after_frames") or 0.0))
        cm = r.get("color_multiplier") or [1.0, 1.0, 1.0]
        for i in range(3):
            out[i] *= max(0.0, float(cm[i])) ** cf
        if fade > 0 and frame < fade:
            out[3] *= clamp((frame + 1.0) / fade)
        else:
            out[3] *= clamp(float(r.get("alpha_multiplier", 1.0)), 0.0, 2.0) ** af
        return out
    if not k:
        return base
    if fade > 0 and frame < fade:
        v0 = k["values"][0]
        return [base[0] * v0[0], base[1] * v0[1], base[2] * v0[2], base[3] * clamp((frame + 1.0) / fade)]
    per = float(k.get("period_frames") or r.get("life_frames") or 0.0)
    if per <= 0:
        return base
    age = max(0.0, frame - fade) + float(k.get("start_frame") or 0.0)
    fo = float(r.get("color_fade_out_after_frames") or 0.0)
    if fo > 0:
        age = min(age, fo)
    if int(k.get("flags_u32") or 0) & 0x80000000:
        age = age % per
    else:
        age = min(per, age)
    times = [float(x) * per for x in k["times"]]
    val = k["values"][3]
    if age <= times[0]:
        val = k["values"][0]
    else:
        for i in range(1, 4):
            if age <= times[i]:
                span = times[i] - times[i - 1]
                t = 0.0 if span == 0 else clamp((age - times[i - 1]) / span)
                val = [k["values"][i - 1][j] + (k["values"][i][j] - k["values"][i - 1][j]) * t for j in range(4)]
                break
    out = [base[i] * val[i] for i in range(4)]
    if fo > 0 and frame > fade + fo:
        out[3] *= max(0.0, float(r.get("key_alpha_multiplier", 1.0))) ** (frame - fade - fo)
    return out


def select_stop_rule(event: dict[str, Any], effect_no: int | None, birth_time: float) -> dict[str, Any] | None:
    rules = list(event.get("native_stop_rules") or event.get("stopRules") or [])
    best = None
    for rule in rules:
        if not rule:
            continue
        ef = rule.get("effect_no_filter")
        if ef is not None and effect_no is not None and int(ef) != int(effect_no):
            continue
        if float(rule["time"]) < birth_time - 1e-6:
            continue
        if best is None or float(rule["time"]) < float(best["time"]):
            best = rule
    return best


def stop_state(move: dict[str, Any] | None, event: dict[str, Any], at: float, birth_time: float, effect_no: int | None) -> tuple[bool, float]:
    rule = select_stop_rule(event, effect_no, birth_time)
    if not rule or at < float(rule["time"]) or (int((move or {}).get("flags_u32") or 0) & 0x8000):
        return True, 1.0
    total = float((move or {}).get("stop_fade_frames_override") or rule.get("fade_frames") or 0.0)
    delay = float((move or {}).get("stop_delay_frames") or 0.0)
    elapsed_f = max(0.0, (at - float(rule["time"])) * FPS)
    if elapsed_f <= delay:
        return True, 1.0
    rem = total - (elapsed_f - delay)
    if rem <= 0.0:
        return False, 0.0
    return True, (0.0 if total <= 0 else clamp(rem / total))


def transform_native_move(move: dict[str, Any], M: np.ndarray) -> dict[str, Any]:
    out = dict(move)
    p = np.array([*(move.get("position_raw") or [0.0, 0.0, 0.0]), 1.0], dtype=np.float64)
    p2 = M @ p
    out["position_raw"] = [float(p2[0]), float(p2[1]), float(p2[2])]
    R3 = M[:3, :3]
    for fld in ("speed_raw", "acceleration_raw"):
        v = np.array(move.get(fld) or [0.0, 0.0, 0.0], dtype=np.float64)
        v2 = R3 @ v
        out[fld] = [float(v2[0]), float(v2[1]), float(v2[2])]
    return out


def birth_emitter_matrix(r: dict[str, Any], birth: dict[str, Any], clear_trans: bool = False) -> np.ndarray:
    rate = abs(float((r.get("texture") or {}).get("time_rate_raw", 1.0))) or 1.0
    age = max(0.0, float(birth.get("frame") or 0.0)) * float((r.get("texture") or {}).get("time_rate_raw", 1.0))
    em = r.get("emitter_move")
    if em:
        ep, er = motion_sample(em, age, rate, skip_first=False)
        uniform = not (int(em.get("flags_u32") or 0) & 0x00100000)
        es = size_sample({
            "width": em.get("width_raw", 1.0), "height": em.get("height_raw", 1.0), "depth": em.get("depth_raw", 1.0),
            "uniform_size": uniform, "move": em, "size_mode": em.get("size_animation_type_raw", 0),
            "size_keys": em.get("size_keys"), "size_shared_initial": em.get("size_shared_initial", 1.0),
            "size_add": em.get("size_add"), "size_multiplier": em.get("size_multiplier"),
            "size_add_shared": em.get("size_add_shared"), "size_multiplier_shared": em.get("size_multiplier_shared"),
            "depth_add": em.get("depth_add"), "depth_multiplier": em.get("depth_multiplier"),
        }, age)
        M = mat4_compose(ep, euler_zyx_rad(er), es)
    else:
        M = mat4_identity()
    eu = birth.get("euler") or [0.0, 0.0, 0.0]
    if any(abs(x) > 1e-9 for x in eu):
        R_eu = np.eye(4, dtype=np.float64)
        R_eu[:3, :3] = euler_zyx_rad(eu)
        M = M @ R_eu
    lo = birth.get("lineOffset") or [0.0, 0.0, 0.0]
    if not clear_trans and any(abs(x) > 1e-9 for x in lo):
        T_lo = np.eye(4, dtype=np.float64)
        T_lo[:3, 3] = lo
        M = M @ T_lo
    if clear_trans:
        M = M.copy()
        M[:3, 3] = 0.0
        flags1 = int((r.get("native_part_flags") or [0, 0])[1])
        norm_b = bool(flags1 & 0x40000000)
        scale_only = bool(((r.get("call") or {}).get("model_transform") or {}).get("force_emitter_basis"))
        lens = [float(np.linalg.norm(M[:3, c])) for c in range(3)]
        if scale_only:
            M = np.eye(4, dtype=np.float64) if norm_b else np.diag([lens[0], lens[1], lens[2], 1.0])
        elif norm_b:
            for c in range(3):
                if lens[c] > 1e-7:
                    M[:3, c] /= lens[c]
    return M


def emitter_basis(r: dict[str, Any], birth: dict[str, Any]) -> np.ndarray:
    flags = r.get("native_part_flags") or [0, 0]
    mf = bool(((r.get("call") or {}).get("model_transform") or {}).get("force_emitter_basis"))
    forced = bool(mf or r.get("multi_plan") or r.get("cylinder_plan"))
    if mf and (int(flags[1]) & 0x40000000):
        return mat4_identity()
    if ((int(flags[0]) | (0x100000 if forced else 0)) & 0x100021) or (int(flags[1]) & 0x80001):
        return birth_emitter_matrix(r, birth, clear_trans=True)
    return mat4_identity()


def matrix_mode_of(r: dict[str, Any]) -> str:
    if r.get("matrix_mode"):
        return str(r["matrix_mode"])
    esp = r.get("native_esp")
    gkind = (r.get("geometry") or {}).get("kind")
    ordinary = (esp in (0, 4, 5, 41, 42, 44, 118)) or (esp is None and gkind in ("billboard", "epb", "native_builtin", "projection_volume"))
    if not ordinary:
        return "native_parent"
    flags = r.get("native_part_flags") or [0, 0]
    if int(flags[0]) & 0x20:
        return "camera_yaw"
    if int(flags[1]) & 1:
        return "axis_y_to_camera"
    if (int(flags[0]) | (0x100000 if esp in (4, 41, 42) else 0)) & 0x100000:
        return "native_parent"
    return "camera_basis"


# ---------------- Mesh & Texture Builders (Raw Relink Assets Only) ----------------

def next_pow2_le(v: int, cap: int = 512) -> int:
    p = 1
    while p * 2 <= v and p * 2 <= cap:
        p *= 2
    return max(16, p)


def choose_atlas_grid(n_frames: int) -> tuple[int, int]:
    if n_frames <= 1:
        return 1, 1
    if n_frames <= 2:
        return 2, 1
    if n_frames <= 4:
        return 2, 2
    if n_frames <= 8:
        return 4, 2
    if n_frames <= 16:
        return 4, 4
    if n_frames <= 32:
        return 8, 4
    return 8, 8


def decode_relink_rgba(tmeta: dict[str, Any]) -> np.ndarray:
    """Decode raw mip0 RGBA uint8 [H, W, 4] from relink_source texture entry."""
    raw = base64.b64decode(tmeta["rgba_base64"])
    w, h = int(tmeta["width"]), int(tmeta["height"])
    return np.frombuffer(raw[: w * h * 4], dtype=np.uint8).reshape(h, w, 4).copy()


def subdivide_quad_grid(pos: np.ndarray, nrm: np.ndarray, uv: np.ndarray, uv2: np.ndarray,
                        vc_a: np.ndarray, ix: np.ndarray, n_sub: int = 8) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """Subdivide low-vertex planar quad(s) (4 verts / 2 tris per quad) into an n_sub x n_sub grid
    by exact bilinear interpolation so FLVER vertex alpha captures raw mask gradients smoothly."""
    if len(pos) > 32 or len(ix) % 6 != 0:
        return pos, nrm, uv, uv2, vc_a, ix
    # Check each pair of triangles shares 4 vertices forming a quad
    n_quads = len(ix) // 6
    out_p, out_n, out_u, out_u2, out_a, out_ix = [], [], [], [], [], []
    base_v = 0
    for q in range(n_quads):
        t0 = ix[q * 6 : q * 6 + 3]
        t1 = ix[q * 6 + 3 : q * 6 + 6]
        uniq = list(dict.fromkeys([int(x) for x in t0] + [int(x) for x in t1]))
        if len(uniq) != 4:
            return pos, nrm, uv, uv2, vc_a, ix
        # Find 4 corners sorted by UV (u00, u10, u01, u11)
        us = uv[uniq]
        # Order: min(u+v) -> (0,0), max(u-v) -> (1,0), min(u-v) -> (0,1), max(u+v) -> (1,1)
        s_add = us[:, 0] + us[:, 1]
        s_sub = us[:, 0] - us[:, 1]
        i00 = uniq[int(np.argmin(s_add))]
        i11 = uniq[int(np.argmax(s_add))]
        rem = [k for k in uniq if k not in (i00, i11)]
        if len(rem) != 2:
            return pos, nrm, uv, uv2, vc_a, ix
        if (uv[rem[0], 0] - uv[rem[0], 1]) >= (uv[rem[1], 0] - uv[rem[1], 1]):
            i10, i01 = rem[0], rem[1]
        else:
            i10, i01 = rem[1], rem[0]
        for gy in range(n_sub + 1):
            ty = gy / n_sub
            for gx in range(n_sub + 1):
                tx = gx / n_sub
                w00 = (1.0 - tx) * (1.0 - ty)
                w10 = tx * (1.0 - ty)
                w01 = (1.0 - tx) * ty
                w11 = tx * ty
                out_p.append(w00 * pos[i00] + w10 * pos[i10] + w01 * pos[i01] + w11 * pos[i11])
                nn = w00 * nrm[i00] + w10 * nrm[i10] + w01 * nrm[i01] + w11 * nrm[i11]
                nl = float(np.linalg.norm(nn))
                out_n.append(nn / nl if nl > 1e-8 else np.array([0.0, 0.0, 1.0]))
                out_u.append(w00 * uv[i00] + w10 * uv[i10] + w01 * uv[i01] + w11 * uv[i11])
                out_u2.append(w00 * uv2[i00] + w10 * uv2[i10] + w01 * uv2[i01] + w11 * uv2[i11])
                out_a.append(w00 * vc_a[i00] + w10 * vc_a[i10] + w01 * vc_a[i01] + w11 * vc_a[i11])
        stride = n_sub + 1
        for gy in range(n_sub):
            for gx in range(n_sub):
                a = base_v + gy * stride + gx
                b = a + 1
                c = a + stride
                d = c + 1
                out_ix.extend([a, b, c, b, d, c])
        base_v += stride * stride
    return (
        np.asarray(out_p, dtype=np.float64),
        np.asarray(out_n, dtype=np.float64),
        np.asarray(out_u, dtype=np.float64),
        np.asarray(out_u2, dtype=np.float64),
        np.asarray(out_a, dtype=np.float64),
        np.asarray(out_ix, dtype=np.int64),
    )


def make_crossed_planes_raw(pos: np.ndarray, nrm: np.ndarray, uv: np.ndarray, ix: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """Duplicate a single vertical quad rotated 90 deg around Y (like Relink primitive:10) so axis_y_to_camera
    layers read cleanly from both behind and oblique angles while preserving live UV scroll."""
    Ry90 = np.array([[0.0, 0.0, 1.0], [0.0, 1.0, 0.0], [-1.0, 0.0, 0.0]])
    p2 = (Ry90 @ pos.T).T
    n2 = (Ry90 @ nrm.T).T
    nv = len(pos)
    return (
        np.vstack([pos, p2]),
        np.vstack([nrm, n2]),
        np.vstack([uv, uv]),
        np.concatenate([ix, ix + nv]),
    )


def make_spring_strip_raw(
    r: dict[str, Any],
    init_mv: dict[str, Any] | None,
    basis_M: np.ndarray,
    parent_eval,
    birth_time: float,
    rate: float,
    snap_f: float,
) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray, float]:
    """Simulate Relink ESP118 (relink_native_ribbons.js) curved spring strip up to representative frame snap_f.
    Returns (pos_rel_world, nrm, uv, uv2, ix, ref_width) centered at head_world(snap_f) with unit width scaling."""
    plan = r["ribbon_plan"]
    init_rib = r.get("ribbon_initial") or init_ribbon_plan(plan, NativeRandom(int(r.get("preview_seed") or 0)))
    follow_space = bool(plan.get("follow_space"))
    step = abs(float(rate)) or 1.0
    end_f = max(1.0, float(snap_f))

    def head_state(age_f: float) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        t_abs = birth_time + age_f / (FPS * step)
        p_M, _ = parent_eval(t_abs)
        mp, mrot = motion_sample(init_mv, age_f, step, skip_first=True)
        loc_M = mat4_compose(mp, euler_zyx_rad(mrot), [1.0, 1.0, 1.0])
        M = basis_M @ loc_M
        M[:3, 3] = np.asarray(mp, dtype=np.float64)
        M_world = p_M @ M
        return M_world, p_M, np.asarray(mp, dtype=np.float64)

    M0, p_M0, mp0 = head_state(0.0)
    head0 = mp0.copy() if follow_space else M0[:3, 3].copy()
    grav = np.asarray(init_rib["gravity"], dtype=np.float64).copy()
    if plan.get("gravity_mode"):
        grav = p_M0[:3, :3] @ grav

    count = max(2, int(plan.get("point_count") or 5))
    centers = [head0.copy() for _ in range(count)]
    vel = [grav * float(i) for i in range(count)]
    rest = float(init_rib["rest"])
    growth = float(init_rib["growth"])
    stiff = float(init_rib["stiffness"])
    damp_base = float(init_rib["damping"])
    delay = float(plan.get("grow_delay_frames") or 0.0)

    age = 0.0
    M_cur, p_M_cur = M0, p_M0
    while age < end_f - 1e-6:
        dt = min(step, end_f - age)
        after = age + dt
        M_cur, p_M_cur, mp_cur = head_state(after)
        centers[0] = mp_cur.copy() if follow_space else M_cur[:3, 3].copy()
        damp = damp_base if abs(dt - 1.0) <= 1e-6 else (damp_base ** max(dt, 1e-7))
        for pt in range(1, count):
            delta = centers[pt - 1] - centers[pt]
            vel[pt] = (vel[pt] + (stiff * delta + grav) * dt) * damp
            centers[pt] = centers[pt] + vel[pt] * dt
        if rest > 0.0:
            r2 = rest * rest
            for pt in range(1, count):
                d = centers[pt] - centers[pt - 1]
                l2 = float(np.dot(d, d))
                if l2 > r2 and l2 > 1e-12:
                    centers[pt] = centers[pt - 1] + d * (rest / math.sqrt(l2))
        delay = max(0.0, delay - dt)
        if delay <= 0.0:
            rest += growth * dt
            if rest <= 0.0:
                rest = 0.02
                break
        age = after

    if follow_space:
        pts_w = [(p_M_cur @ np.array([c[0], c[1], c[2], 1.0], dtype=np.float64))[:3] for c in centers]
    else:
        pts_w = [c.copy() for c in centers]

    # Catmull-Rom subdivision matching length_subdivisions
    subdiv = max(1, min(8, int(plan.get("length_subdivisions") or 4)))
    curve_pts: list[np.ndarray] = []
    for seg in range(count - 1):
        p0 = pts_w[max(0, seg - 1)]
        p1 = pts_w[seg]
        p2 = pts_w[seg + 1]
        p3 = pts_w[min(count - 1, seg + 2)]
        n_st = subdiv if seg < count - 2 else subdiv + 1
        for s_i in range(n_st):
            t = s_i / subdiv
            t2 = t * t
            t3 = t2 * t
            pt = 0.5 * (
                (2.0 * p1)
                + (-p0 + p2) * t
                + (2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) * t2
                + (-p0 + 3.0 * p1 - 3.0 * p2 + p3) * t3
            )
            curve_pts.append(pt)
    if len(curve_pts) < 2:
        curve_pts = [pts_w[0], pts_w[0] + np.array([0.0, 0.4, 0.0])]

    head_ref = curve_pts[0].copy()
    ref_w = max(0.02, float(size_sample(r, end_f)[0]) * max(0.1, float(np.linalg.norm(p_M_cur[:3, 0]))))
    dir_hint = M_cur[:3, 0].copy()
    dn = float(np.linalg.norm(dir_hint))
    dir_hint = (dir_hint / dn) if dn > 1e-6 else np.array([1.0, 0.0, 0.0])

    uv_p = list(init_rib["uv"])
    uv2_p = list(init_rib["uv2"])
    uv_vel = init_rib.get("uv_velocity") or [0.0, 0.0]
    u0 = float(uv_p[0]) + float(uv_vel[0]) * end_f
    v0 = float(uv_p[1]) + float(uv_vel[1]) * end_f
    w_sc, l_sc = float(uv_p[2]), float(uv_p[3])
    w_sc2, l_sc2 = float(uv2_p[2]), float(uv2_p[3])

    n_r = len(curve_pts)
    pos_list, nrm_list, uv_list, uv2_list, ix_list = [], [], [], [], []
    # Two orthogonal ribbon blades along the 3D curve so both behind and oblique cameras see full thickness
    for blade in (0, 1):
        base_v = len(pos_list)
        prev_side = None
        for r_i in range(n_r):
            p_prev = curve_pts[max(0, r_i - 1)]
            p_next = curve_pts[min(n_r - 1, r_i + 1)]
            tang = p_next - p_prev
            tl = float(np.linalg.norm(tang))
            tang = (tang / tl) if tl > 1e-6 else np.array([0.0, 1.0, 0.0])
            side1 = dir_hint - tang * float(np.dot(dir_hint, tang))
            s1l = float(np.linalg.norm(side1))
            if s1l <= 1e-5:
                alt = np.array([1.0, 0.0, 0.0]) if abs(tang[0]) < 0.9 else np.array([0.0, 0.0, 1.0])
                side1 = np.cross(tang, alt)
                s1l = float(np.linalg.norm(side1))
            side1 = side1 / max(s1l, 1e-8)
            side2 = np.cross(tang, side1)
            s2l = float(np.linalg.norm(side2))
            side2 = side2 / max(s2l, 1e-8)
            side = side1 if blade == 0 else side2
            nrm_v = side2 if blade == 0 else -side1
            if prev_side is not None and float(np.dot(side, prev_side)) < 0.0:
                side = -side
                nrm_v = -nrm_v
            prev_side = side

            v_frac = r_i / max(1, n_r - 1)
            c_rel = curve_pts[r_i] - head_ref
            half_w = 0.5 * ref_w * (1.0 - 0.35 * v_frac)
            for col_i, u_frac in enumerate((0.0, 1.0)):
                off = (u_frac - 0.5) * 2.0 * half_w
                pos_list.append(c_rel + side * off)
                nrm_list.append(nrm_v)
                uv_list.append([u0 + u_frac * w_sc, v0 + v_frac * l_sc])
                uv2_list.append([u_frac * w_sc2, v_frac * l_sc2])
            if r_i < n_r - 1:
                a = base_v + r_i * 2
                b = a + 1
                c_i = a + 2
                d_i = a + 3
                ix_list.extend([a, b, c_i, b, d_i, c_i])

    return (
        np.asarray(pos_list, dtype=np.float64),
        np.asarray(nrm_list, dtype=np.float64),
        np.asarray(uv_list, dtype=np.float64),
        np.asarray(uv2_list, dtype=np.float64),
        np.asarray(ix_list, dtype=np.int64),
        ref_w,
    )


def make_projection_quad(gsrc: dict[str, Any]) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """Convert Relink projection_volume box (primitive:20) into a flat quad on its local XY projection plane
    with exact relink_pixel_shader.js line 144 UVs: uv = 1.0 + local.xy (clamped to [0, 1])."""
    pts = np.asarray(gsrc["positions"], dtype=np.float64).reshape(-1, 3)
    x0, x1 = float(pts[:, 0].min()), float(pts[:, 0].max())
    y0, y1 = float(pts[:, 1].min()), float(pts[:, 1].max())
    # In Relink projection_volume: uv = 1.0 + local.xy -> active box is [-1, 0]x[-1, 0] or centered [-0.5, 0.5]
    if x1 <= 0.05 and x0 <= -0.95:
        ux0, ux1 = 1.0 + x0, 1.0 + x1
        uy0, uy1 = 1.0 + y0, 1.0 + y1
    else:
        ux0, ux1, uy0, uy1 = 0.0, 1.0, 0.0, 1.0
    pos = np.array([[x0, y0, 0.0], [x1, y0, 0.0], [x1, y1, 0.0], [x0, y1, 0.0]], dtype=np.float64)
    nrm = np.array([[0.0, 0.0, 1.0]] * 4, dtype=np.float64)
    uv = np.array([[ux0, uy0], [ux1, uy0], [ux1, uy1], [ux0, uy1]], dtype=np.float64)
    ix = np.array([0, 1, 2, 0, 2, 3], dtype=np.int64)
    return pos, nrm, uv, ix


def make_body_shell_raw(radius_bot: float = 0.25, radius_top: float = 0.20, height: float = 1.35,
                        y0: float = 0.18, segs: int = 24, rings: int = 8) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """Body-hugging vertical shell substituting Relink esp=61 native_host_mesh projection."""
    pts, nrms, uvs, idx = [], [], [], []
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
    stride = segs + 1
    for r in range(rings):
        for s in range(segs):
            i0 = r * stride + s
            idx.extend([i0, i0 + 1, i0 + stride, i0 + 1, i0 + stride + 1, i0 + stride])
    return (
        np.asarray(pts, dtype=np.float64),
        np.asarray(nrms, dtype=np.float64),
        np.asarray(uvs, dtype=np.float64),
        np.asarray(idx, dtype=np.int64),
    )


# ---------------- Main Converter Engine ----------------

class RelinkToNrConverter:
    def __init__(self, work_root: Path):
        self.work_root = work_root
        self.vfx_dir = work_root / "vfx"
        self.cfg = json.loads((self.vfx_dir / "vfx.json").read_text(encoding="utf-8-sig"))
        self.conv_cfg = self.cfg.get("converter") or {}
        self.overrides = self.conv_cfg.get("overrides") or {}
        self.spec_dir = self.vfx_dir / "preview/spec/v1"
        self.tex_out = self.spec_dir / "tex"
        self.tex_out.mkdir(parents=True, exist_ok=True)

        # Global deduplicated asset registries across all moves in workspace
        self.textures_meta: dict[str, dict[str, Any]] = {}
        self.tex_sig_to_key: dict[tuple, str] = {}
        self.tex_counter = 0
        self.texture_radiance: dict[str, float] = {}
        self.sample_images: dict[str, np.ndarray] = {}
        self.material_atlases: dict[tuple, tuple] = {}
        self.lane_keys: dict[tuple, str] = {}

        self.meshes: dict[str, dict[str, Any]] = {}
        self.model_sig_to_owner: dict[tuple, str] = {}  # sig -> owner group key
        self.model_sig_to_mesh: dict[tuple, str] = {}
        self.model_keys_ordered: list[str] = []

        self.groups: list[dict[str, Any]] = []
        self.group_keys_used: set[str] = set()
        self.fxr_nodes_by_probe: dict[int, list[dict[str, Any]]] = {}
        self.fxr_dur_by_probe: dict[int, float] = {}
        self.report_layers: list[dict[str, Any]] = []
        self.unstopped: dict[str, set[int]] = {}

        # Cached Relink textures & geometries per move
        self.relink_textures: dict[str, dict[str, Any]] = {}
        self.relink_geometries: dict[str, dict[str, Any]] = {}
        self.rgba_cache: dict[str, np.ndarray] = {}

    def _safe_key(self, prefix: str) -> str:
        clean = re.sub(r"[^a-z0-9_]", "_", prefix.lower())
        clean = re.sub(r"_+", "_", clean).strip("_")[:24]
        if clean not in self.group_keys_used:
            self.group_keys_used.add(clean)
            return clean
        i = 1
        while f"{clean}_{i}" in self.group_keys_used:
            i += 1
        k = f"{clean}_{i}"
        self.group_keys_used.add(k)
        return k

    def _get_raw_rgba(self, tid: str) -> tuple[np.ndarray, str]:
        if tid not in self.rgba_cache:
            tmeta = self.relink_textures[tid]
            self.rgba_cache[tid] = decode_relink_rgba(tmeta)
        return self.rgba_cache[tid], str(self.relink_textures[tid].get("color_space", "srgb"))

    def _radiance_at_texture(self, tid: str) -> float:
        """Representative linear texel radiance, weighted toward visible pixels."""
        if tid not in self.texture_radiance:
            image, space = self._get_raw_rgba(tid)
            stride = max(1, min(image.shape[:2]) // 96)
            pixels = image[::stride, ::stride].astype(np.float32) / 255.0
            pixels = pixels[pixels[..., 3] >= 0.5 * pixels[..., 3].max()]
            if len(pixels):
                rgb = vl.srgb_to_lin(pixels[:, :3]) if space == "srgb" else pixels[:, :3]
                level = np.quantile(rgb.max(axis=1), 0.75)
            else:
                level = 1.0
            self.texture_radiance[tid] = max(1.0 / 16.0, float(level))
        return self.texture_radiance[tid]

    def _extract_tex_cc_tone(self, r: dict[str, Any]) -> tuple[float, float, float]:
        """Extract Relink static pixel_parameters color_correction.y and tone_initial (a0, a1)."""
        p = (r.get("texture") or {}).get("pixel_parameters") or {}
        if not p.get("color_correction_enabled"):
            return 0.0, 0.0, 0.0
        cc = p.get("color_correction") or [0.0, 0.0]
        cc_y = float(cc[1]) if len(cc) > 1 else 0.0
        flags1 = int((r.get("native_part_flags") or [0, 0])[1])
        t0, t1 = 0.0, 0.0
        if p.get("tone_enabled") or (flags1 & 0x20000000):
            ti = p.get("tone_initial") or [0.0, 0.0]
            t0 = float(ti[0]) if len(ti) > 0 else 0.0
            t1 = float(ti[1]) if len(ti) > 1 else 0.0
        return round(cc_y, 4), round(t0, 4), round(t1, 4)

    def register_raw_texture(self, tids: list[str], color_mode: str, is_normal: bool = False,
                             cc_y: float = 0.0, tone0: float = 0.0, tone1: float = 0.0,
                             apply_native_alpha: bool = False, gamma_alpha: float = 0.0,
                             alpha_boost: float = 1.0, ps_gate: tuple = (), replace_alpha: bool = False,
                             use_mask_alpha: bool = False, alpha_curve: tuple = (), billboard_mask: bool = False,
                             sum_gate: bool = False, billboard_rim: tuple = ()) -> tuple[str, int, int]:
        """Export raw Relink texture (or unmodified flipbook grid atlas) as power-of-2 PNG.
        color_mode:
          - 'lin': linearize RGB via exact IEC srgb_to_lin if Relink source is srgb (for S[A]_Soft_NoLight BC7_UNORM)
          - 'bb': encode sqrt(linear RGB) for the native 603 texture lane
          - 'raw': keep exact raw uint8 bytes (normal maps & distortion masks)
        Applies exact Relink pixel-shader tone_initial, m_ColorCorrection.y, nativeAlpha(a)=a*a+ga*(a-a*a),
        a representative self-mask gate, or source mask channel swizzling when required by the NR sampler.
        Texture transforms model material arithmetic at import time; the RGB and mask images stay separate.
        Returns (tex_key, cols, rows).
        """
        valid_tids = [t for t in tids if t and t in self.relink_textures]
        if not valid_tids:
            # Fallback 64x64 radial mask ONLY when Distortion has no Relink mask texture
            sig = ("__fallback_radial__", color_mode, is_normal)
            if sig in self.tex_sig_to_key:
                return self.tex_sig_to_key[sig], 1, 1
            rm = vl.radial_mask(64, 64)
            arr = np.stack([rm, rm, rm, rm], axis=-1).astype(np.float32)
            self.tex_counter += 1
            tkey = f"t_rad_{self.tex_counter:02d}"
            self.textures_meta[tkey] = vl.save_tex(self.tex_out, tkey, arr, mips="box", is_normal=is_normal)
            self.tex_sig_to_key[sig] = tkey
            return tkey, 1, 1

        n = len(valid_tids)
        cols, rows = choose_atlas_grid(n)
        cc_q = round(float(cc_y), 3) if color_mode != "raw" else 0.0
        t0_q = round(float(tone0), 3) if color_mode != "raw" else 0.0
        t1_q = round(float(tone1), 3) if color_mode != "raw" else 0.0
        na_flag = bool(apply_native_alpha) and (color_mode != "raw")
        ga_q = round(float(gamma_alpha), 3) if na_flag else 0.0
        ps_gate = tuple(round(float(v), 3) for v in ps_gate)
        # Quantize alpha_boost cleanly to avoid texture proliferation while matching Relink clamp(a*boost,0,1)
        ab_raw = float(alpha_boost) if color_mode != "raw" else 1.0
        if ab_raw <= 1.08:
            ab_q = 1.0
        elif ab_raw <= 4.0:
            ab_q = round(ab_raw * 2.0) / 2.0
        else:
            ab_q = float(round(min(20.0, ab_raw)))
        sig = (tuple(valid_tids), color_mode, is_normal, cols, rows, cc_q, t0_q, t1_q, na_flag,
               ga_q, ab_q, ps_gate, replace_alpha, use_mask_alpha, alpha_curve, billboard_mask, sum_gate,
               billboard_rim)
        if sig in self.tex_sig_to_key:
            return self.tex_sig_to_key[sig], cols, rows

        if billboard_rim:
            mask_id, mask_gamma, initial_alpha, rim_width = billboard_rim
            raw_mask, _ = self._get_raw_rgba(mask_id)
            mask_distribution = np.sort(source_alpha(raw_mask[..., 3].astype(np.float32) / 255, mask_gamma).ravel())

        def conv_frame(tid: str, target_wh: tuple[int, int] | None = None) -> np.ndarray:
            arr_u8, cs = self._get_raw_rgba(tid)
            if target_wh is not None and (arr_u8.shape[1], arr_u8.shape[0]) != target_wh:
                im = Image.fromarray(arr_u8, mode="RGBA").resize(target_wh, Image.Resampling.LANCZOS)
                arr_u8 = np.asarray(im, dtype=np.uint8)
            arr_f = arr_u8.astype(np.float32) / 255.0
            if color_mode == "raw":
                if use_mask_alpha:
                    arr_f[..., :3] = arr_f[..., 3:4]
                if billboard_mask:
                    mask = source_alpha(arr_f[..., 3:4], gamma_alpha)
                    arr_f[..., :3] = np.clip(np.exp(mask - 0.65), 0, 1) if sum_gate else mask
                    arr_f[..., 3] = 1.0
                return arr_f
            # Work in linear RGB for exact Relink shader tone + colorCorrection.y
            if color_mode in ("lin", "bb"):
                rgb_lin = vl.srgb_to_lin(arr_f[..., :3]) if cs == "srgb" else arr_f[..., :3].copy()
                if abs(t0_q) > 1e-4:
                    rgb_lin = np.clip(rgb_lin * (1.0 - t0_q) + t0_q, 0.0, 1.0)
                if abs(t1_q) > 1e-4:
                    arr_f[..., 3] = np.clip(arr_f[..., 3] * (1.0 - t1_q) + t1_q, 0.0, 1.0)
                if abs(cc_q) > 1e-4:
                    lum = (rgb_lin[..., 0] * 0.298912 + rgb_lin[..., 1] * 0.586611 + rgb_lin[..., 2] * 0.114478)[..., None]
                    if cc_q < 0.0:
                        k = min(1.0, abs(cc_q))
                        inv_lum = np.maximum(0.0, abs(cc_q) - lum)
                        rgb_lin = rgb_lin * (1.0 - k) + inv_lum * k
                    else:
                        rgb_lin = rgb_lin * (1.0 - cc_q) + lum * cc_q
                if color_mode == "lin":
                    arr_f[..., :3] = np.clip(rgb_lin, 0.0, 1.0)
                else:
                    # NR BB_FS squares v.rgb.
                    if billboard_rim:
                        # Estimate how often a given color-alpha texel lands in the
                        # source rim after its independently scrolling mask is sampled.
                        cutoff = 1 - initial_alpha - arr_f[..., 3]
                        first = np.searchsorted(mask_distribution, cutoff)
                        last = np.searchsorted(mask_distribution, cutoff + rim_width)
                        visible = np.maximum(1, len(mask_distribution) - first)
                        rim = np.clip((last - first) / visible, 0, 1)
                        rgb_lin *= (0.10 + 0.90 * rim)[..., None]
                    arr_f[..., :3] = np.sqrt(np.clip(rgb_lin, 0.0, 1.0))
            a = arr_f[..., 3]
            if sum_gate:
                # Retain zero/very-low original-alpha support before the
                # exponential map of the source additive mask threshold.
                a = np.where(a > 0.028, np.clip(np.exp(a - 0.65), 0, 1), 0.0)
            if replace_alpha:
                a = np.ones_like(a)
            elif na_flag:
                a = source_alpha(a, ga_q)
            if ps_gate:
                gate, rate, mode, weight, gamma = ps_gate
                combined = mask_combine(a, source_alpha(a, gamma), int(mode), weight)
                a = a * np.clip((combined + gate - 1.0) * rate, 0.0, 1.0)
            if alpha_curve:
                amount, start, end = alpha_curve
                if abs(amount) > 1e-6 and abs(end - start) > 1e-6:
                    q = np.clip((a - start) / (end - start), 0.0, 1.0)
                    a = a + amount * (q * q * (3.0 - 2.0 * q) - a)
            arr_f[..., 3] = np.clip(a, 0.0, 1.0)
            if ab_q > 1.01:
                arr_f[..., 3] = np.clip(arr_f[..., 3] * ab_q, 0.0, 1.0)
            return arr_f

        if n == 1:
            arr0, _ = self._get_raw_rgba(valid_tids[0])
            h0, w0 = arr0.shape[:2]
            wt, ht = next_pow2_le(w0, 512), next_pow2_le(h0, 512)
            out_f = conv_frame(valid_tids[0], (wt, ht))
        else:
            arr0, _ = self._get_raw_rgba(valid_tids[0])
            h0, w0 = arr0.shape[:2]
            max_cell_w = 1024 // cols
            max_cell_h = 1024 // rows
            cw = next_pow2_le(min(w0, max_cell_w), max_cell_w)
            ch = next_pow2_le(min(h0, max_cell_h), max_cell_h)
            out_f = np.zeros((rows * ch, cols * cw, 4), dtype=np.float32)
            for idx, tid in enumerate(valid_tids[: cols * rows]):
                c = idx % cols
                rw = idx // cols
                out_f[rw * ch : (rw + 1) * ch, c * cw : (c + 1) * cw] = conv_frame(tid, (cw, ch))

        self.tex_counter += 1
        leaf = Path(valid_tids[0]).stem
        short = re.sub(r"[^a-z0-9]+", "_", leaf.lower()).strip("_")[:14]
        tkey = f"t{self.tex_counter:02d}_{short}"
        if tkey in self.textures_meta:
            tkey = f"t{self.tex_counter:02d}"
        self.textures_meta[tkey] = vl.save_tex(self.tex_out, tkey, out_f, mips="box", is_normal=is_normal)
        self.tex_sig_to_key[sig] = tkey
        return tkey, cols, rows

    def _color_tex_sequence(self, r: dict[str, Any]) -> tuple[list[str], dict[str, Any] | None]:
        ts = (r.get("texture_settings") or {}).get("color")
        if ts and ts.get("exported_ordinals") and ts.get("texture_ids"):
            ords = list(ts["exported_ordinals"])
            tids = [ts["texture_ids"].get(str(o)) for o in ords]
            tids = [t for t in tids if t and t in self.relink_textures]
            if tids:
                return tids, ts
        tid = r.get("texture_id")
        return ([tid] if tid and tid in self.relink_textures else []), ts

    def _choose_model_program(self, r, effect_kind, is_body_shell):
        if is_body_shell:
            return "soft_nolight"
        p = (r.get("texture") or {}).get("pixel_parameters") or {}
        ns = p.get("native_shader") or {}
        shader = ns.get("kind")
        has_mask = r.get("mask_texture_id") in self.relink_textures
        has_flow = r.get("normal_texture_id") in self.relink_textures
        mode, weight = mask_blend(r)
        if shader == "screen_distortion":
            return "magic_dagger"
        if r.get("native_second_uv") or effect_kind == "projection_volume":
            return "soft_nolight"
        if ns.get("soft_particle") and ns.get("soft_before_threshold") and not has_mask:
            return "soft_nolight"
        # This family relates opacity to emitted red, so preserve purely absorptive/signed
        # layers in the RGBA family. Select a second sampler only if it does visible work.
        rgb = (r.get("rgba") or [1, 1, 1])[:3]
        edge = ns.get("edge_color") or [0, 0, 0, 0]
        if max(rgb) < 0.2 and (ns.get("edge_multiply") or max(edge[:3]) < 2.0):
            return "soft_nolight"
        if shader in PS_MASK_KINDS or (has_mask and weight > 0 and mode in (0, 1)) or has_flow:
            return "magic_dagger"
        return "soft_nolight"

    def _sample_material_lane(self, r, channel, frame, rate, uv, delta=None):
        fallback = r.get(channel + "_texture_id" if channel != "color" else "texture_id")
        init = (r.get("texture_initial") or {}).get(channel)
        settings = (r.get("texture_settings") or {}).get(channel) or {}
        if init:
            sample = tex_anim_sample(init, frame, rate)
            tid = (settings.get("texture_ids") or {}).get(str(sample["frame_index"]), fallback)
            u, v = vl.relink_texture_uv(
                *uv, *sample["scale"], *sample["offset"], sample["roll"] * 90.0
            )
            sampler = sample["sampler"]
        else:
            tid, (u, v), sampler = fallback, uv, {}
        if tid not in self.relink_textures:
            tid = fallback
        if tid not in self.relink_textures:
            return None
        if delta is not None:
            u, v = u + delta[..., 0], v + delta[..., 1]
        if tid not in self.sample_images:
            raw, space = self._get_raw_rgba(tid)
            arr = raw.astype(np.float32) / 255.0
            if space == "srgb":
                arr[..., :3] = vl.srgb_to_lin(arr[..., :3])
            self.sample_images[tid] = arr
        wrap_s = int(sampler.get("wrap_s", 0))
        wrap_t = int(sampler.get("wrap_t", 0))
        if wrap_s == 2:
            u, wrap_s = 1.0 - np.abs(np.mod(u, 2.0) - 1.0), 1
        if wrap_t == 2:
            v, wrap_t = 1.0 - np.abs(np.mod(v, 2.0) - 1.0), 1
        return vl.sample_wrap_bilinear(self.sample_images[tid], u, v, wrap_s, wrap_t)

    def _requires_sampled_rgba(self, r, geometry_kind):
        if geometry_kind not in ("effect_model", "epb", "billboard") or r.get("native_second_uv") or r.get("ribbon_plan"):
            return False
        shade = ((r.get("texture") or {}).get("pixel_parameters") or {}).get("native_shader") or {}
        kind = shade.get("kind")
        strength = max(abs(v) for v in (shade.get("distortion_rate_initial") or [0, 0])[:2])
        if kind == "distortion_color":
            return geometry_kind == "effect_model" and strength >= 0.08 and r.get("normal_texture_id") in self.relink_textures
        settings = (r.get("texture_settings") or {}).get("color") or {}
        animated_color = (settings.get("speed_frames_per_native_frame", 0) > 0
                          and len(settings.get("exported_ordinals") or []) > 1)
        rate_y = float((shade.get("mask_rate_initial") or [1.0, 1.0])[1])
        edge = shade.get("edge_color") or [0.0, 0.0, 0.0, 0.0]
        has_strong_edge = max(abs(float(x)) for x in edge[:3]) >= 8.0
        return kind in PS_MASK_KINDS and (
            animated_color
            or rate_y >= 1000.0
            or has_strong_edge
            or (strength >= 0.08 and r.get("normal_texture_id") in self.relink_textures)
        )

    def _sampled_rgba_material(self, r, mesh, samples, gates, tint_samples, intensity_samples, rate, blend):
        """Sample the source 2D warp and blend at multiple phases in original mesh UV space."""
        p = (r.get("texture") or {}).get("pixel_parameters") or {}
        shade = p.get("native_shader") or {}
        is_ps = shade.get("kind") in PS_MASK_KINDS
        has_mask = r.get("mask_texture_id") in self.relink_textures
        has_normal = r.get("normal_texture_id") in self.relink_textures
        mode, weight = mask_blend(r)
        ga = float(p.get("gamma_alpha", 0))
        cc, tone_rgb, tone_alpha = self._extract_tex_cc_tone(r)
        rates = np.array(shade.get("distortion_rate_initial") or [0, 0, -0.5, -0.5])
        rates2 = np.array(shade.get("distortion_rate2_initial") or [0, 0, -0.5, -0.5])
        normal_rate = shade.get("normal_rate") or [1, 1, 1, 0]
        mask_rate = shade.get("mask_rate_initial") or [1, 1, 1, 0]
        edge = shade.get("edge_color") or [0, 0, 0, 0]
        edge2 = shade.get("edge_color2") or [0, 0, 0, 0]
        curve = p.get("alpha_curve") or [0, 0, 1]
        uv = np.asarray(mesh["uv"]).reshape(-1, 2)
        lo = uv.min(0)
        span = np.maximum(uv.max(0) - lo, 1e-5)
        cell = 256 if np.max(np.abs(rates[:2])) >= 0.08 else 128
        guard = cell // 16
        extent = cell - 2 * guard
        count = min(24 if cell == 256 else 10, max(3, math.ceil(samples[-1] / (2 if cell == 256 else 1.5)) + 1))
        times = np.linspace(0, samples[-1], count)
        cols, rows = choose_atlas_grid(count)
        grid = (np.arange(cell) + 0.5 - guard) / extent
        base_uv = np.meshgrid(grid * span[0] + lo[0], grid * span[1] + lo[1])
        gates_at = np.interp(times, samples, gates)
        intensity_at = np.interp(times, samples, intensity_samples)
        tint_at = np.stack([np.interp(times, samples, lane) for lane in np.asarray(tint_samples).T], axis=-1)
        tex_initial = r.get("texture_initial") or {}
        signature = (
            "source_rgba", tuple(r.get(k) for k in ("texture_id", "mask_texture_id", "normal_texture_id")),
            tuple(np.round(lo, 5)), tuple(np.round(span, 5)), tuple(np.round(times, 4)), rate, blend,
            tuple(np.round(gates_at, 5)), tuple(np.round(tint_at.ravel(), 5)), tuple(np.round(intensity_at, 5)),
            mode, weight, ga, cc, tone_rgb, tone_alpha, tuple(curve), is_ps,
            tuple(rates), tuple(rates2), tuple(normal_rate), tuple(mask_rate), tuple(edge), tuple(edge2),
            bool(shade.get("edge_multiply")), float(shade.get("soft_depth_rate", 0)),
            tuple((k, json.dumps(tex_initial.get(k), sort_keys=True)) for k in ("color", "mask", "normal")),
        )
        cached = self.material_atlases.get(signature)
        if cached is None:
            atlas = np.zeros((rows * cell, cols * cell, 4), np.float32)
            for i, frame in enumerate(times):
                def sample(channel, delta=None):
                    return self._sample_material_lane(r, channel, frame, rate, base_uv, delta)
                color = sample("color")
                mask = sample("mask") if has_mask else None
                normal = sample("normal") if has_normal else None
                if normal is not None and abs(normal_rate[1]) > 1e-6:
                    n = normal[..., :2]
                    if is_ps:
                        delta = (n + rates[2:]) * rates[:2] * normal_rate[0]
                        mask_delta = (n + rates2[2:]) * rates2[:2] * normal_rate[0]
                    else:
                        delta = (n + rates[2:] * normal_rate[2]) * rates[:2] * normal_rate[0] * normal_rate[2] ** 2
                        mask_delta = delta
                    if np.any(rates[:2]):
                        color += (sample("color", delta) - color) * normal_rate[1]
                    if mask is not None and (is_ps or normal_rate[3] >= 1) and np.any(mask_delta):
                        mask += (sample("mask", mask_delta) - mask) * normal_rate[1]
                alpha = color[..., 3] if mask is not None else source_alpha(color[..., 3], ga)
                combined = alpha
                if mask is not None or is_ps:
                    ma = source_alpha(mask[..., 3] if mask is not None else alpha, ga)
                    combined = mask_combine(alpha, ma, mode, weight)
                gate = gates_at[i]
                if is_ps:
                    alpha = alpha * intensity_at[i] * np.clip((combined + gate - 1.0) * mask_rate[1], 0, 1)
                else:
                    alpha = combined
                if curve[0] and curve[1] != curve[2]:
                    shape = np.clip((alpha - curve[1]) / (curve[2] - curve[1]), 0, 1)
                    alpha += curve[0] * (shape * shape * (3 - 2 * shape) - alpha)
                alpha = np.clip((alpha * (1 - tone_alpha) + tone_alpha) * gate, 0, 1)
                rgb = vl.relink_color_correction(color[..., :3] * (1 - tone_rgb) + tone_rgb, cc) * tint_at[i]
                if is_ps and shade.get("edge_color"):
                    rim2 = np.clip((1 - combined - (gate - edge2[3])) * mask_rate[3], 0, 1)
                    rim = np.clip((1 - combined - (gate - edge[3])) * mask_rate[2], 0, 1)
                    secondary = rgb * (1 + rim2[..., None] * np.asarray(edge2[:3]))
                    primary = rgb * (1 + np.asarray(edge[:3])) if shade.get("edge_multiply") else np.asarray(edge[:3])
                    rgb = secondary * (1 - rim[..., None]) + primary * rim[..., None]
                # Match the source HDR transfer at the visible coverage. This maintains
                # contrast between thin feathers and the fully covered leading rim.
                coverage = alpha[..., None]
                y_in = np.maximum(0.0, rgb) * coverage
                y_pk = np.maximum(np.max(y_in, axis=-1, keepdims=True), 1e-6)
                disp_ch = np.clip(((y_in * (0.15*y_in + 0.05) + 0.004) /
                                   (y_in * (0.15*y_in + 0.50) + 0.06) - 0.06666667) * 1.37906425, 0.0, 0.992)
                disp_pk = np.clip(((y_pk * (0.15*y_pk + 0.05) + 0.004) /
                                   (y_pk * (0.15*y_pk + 0.50) + 0.06) - 0.06666667) * 1.37906425, 0.0, 0.9986)
                y_ch = (disp_ch / (1.0 - disp_ch)) ** (1.0 / NR_TONEMAP_A)
                y_max_nr = (disp_pk / (1.0 - disp_pk)) ** (1.0 / NR_TONEMAP_A)
                y_chroma = y_max_nr * (y_in / y_pk)
                y = 0.42 * y_ch + 0.58 * y_chroma
                fg = np.minimum(96.0, y / np.maximum(coverage, 0.025))
                gx, gy = i % cols, i // cols
                dst = atlas[gy*cell:(gy+1)*cell, gx*cell:(gx+1)*cell]
                dst[..., :3] = fg
                dst[..., 3] = alpha
            peak = np.maximum(atlas[..., :3].max(axis=(0, 1)), 1e-5)
            atlas[..., :3] /= peak
            fingerprint = (False, atlas.shape, hashlib.sha256(np.round(atlas * 255).astype(np.uint8).tobytes()).digest())
            key = self.lane_keys.get(fingerprint)
            if key is None:
                self.tex_counter += 1
                key = f"t{self.tex_counter:03d}_rgba_phase"
                self.textures_meta[key] = vl.save_tex(self.tex_out, key, atlas, mips="box", is_normal=False)
                self.lane_keys[fingerprint] = key
            cached = key, peak.tolist()
            self.material_atlases[signature] = cached
        key, peak = cached
        mesh["uv"] = (((uv - lo) / span * extent + guard) / [cols*cell, rows*cell]).ravel().tolist()
        # Use nearest phase with switches halfway between representative samples.
        steps = [[0, [0, 0]]]
        steps.extend([round((times[i-1] + f) / (2 * FPS * rate), 5),
                      [round(i % cols / cols, 6), round(i // cols / rows, 6)]]
                     for i, f in enumerate(times) if i)
        return {"tex0": key}, steps, peak

    def _magic_material(self, r, mesh, sample_fs, gate_list, rate):
        """Project each source channel into isolated UV cells for the native multi-input shader."""
        p = (r.get("texture") or {}).get("pixel_parameters") or {}
        ns = p.get("native_shader") or {}
        is_ps = ns.get("kind") in PS_MASK_KINDS
        mode, weight = mask_blend(r)
        ga = float(p.get("gamma_alpha", 0.0))
        rate_y = float((ns.get("mask_rate_initial") or [1.0, 1.0])[1])
        has_mask = r.get("mask_texture_id") in self.relink_textures and weight > 1e-5
        screen_tint = ns.get("kind") == "screen_distortion"
        has_flow = r.get("normal_texture_id") in self.relink_textures and not screen_tint
        uv = np.array(mesh["uv"], dtype=np.float64).reshape((-1, 2))
        lo = uv.min(0)
        span = np.maximum(uv.max(0) - lo, 1e-5)
        count = min(9, max(4, math.ceil(sample_fs[-1] / 4) + 1))
        times = np.linspace(0, sample_fs[-1], count).tolist()
        cols, rows = choose_atlas_grid(count)
        cell, guard = 128, 8
        extent = cell - 2 * guard
        x = (np.arange(cell, dtype=np.float64) + 0.5 - guard) / extent
        sample_uv = np.meshgrid(x * span[0] + lo[0], x * span[1] + lo[1])
        cc_y, t0, t1 = self._extract_tex_cc_tone(r)
        frames = (r.get("texture_initial") or {})
        edge = ns.get("edge_color") or [0, 0, 0, 0]
        dark_edge = is_ps and ns.get("edge_multiply") and min(edge[:3]) < 0
        pos_edge = is_ps and not dark_edge and max(float(x) for x in edge[:3]) > 0.05
        baked_gates = tuple(np.round(np.interp(times, sample_fs, gate_list), 4)) if (dark_edge or pos_edge) else ()
        signature = (
            r.get("texture_id"), r.get("mask_texture_id"), r.get("normal_texture_id"), screen_tint,
            tuple(tuple(np.round(axis, 4)) for axis in (lo, span)),
            tuple(round(f, 2) for f in times), rate, is_ps, mode, weight, ga, rate_y, cc_y, t0, t1,
            baked_gates, tuple(edge) if (dark_edge or pos_edge) else (), bool(ns.get("edge_multiply")),
            tuple((k, json.dumps(frames.get(k), sort_keys=True)) for k in ("color", "mask", "normal")),
        )
        scale = min(0.95, max(0.05, rate_y * 0.05)) if is_ps else 0.05

        if signature not in self.material_atlases:
            shape = (rows * cell, cols * cell, 4)
            rgba = np.ones(shape, dtype=np.float32)
            masks = np.zeros(shape, dtype=np.float32)
            flow = np.zeros(shape, dtype=np.float32) if has_flow else None
            for i, f in enumerate(times):
                gx, gy = i % cols, i // cols
                dst = np.s_[gy*cell:(gy+1)*cell, gx*cell:(gx+1)*cell]
                color = self._sample_material_lane(r, "color", f, rate, sample_uv)
                if color is None:
                    raise ValueError("Missing admitted color input")
                rgb = vl.relink_color_correction(color[..., :3] * (1.0 - t0) + t0, cc_y)
                alpha = color[..., 3]
                if screen_tint:
                    normal = self._sample_material_lane(r, "normal", f, rate, sample_uv)
                    alpha = normal[..., 3] if normal is not None else alpha
                    rgb = np.ones_like(rgb)
                source_mask = self._sample_material_lane(r, "mask", f, rate, sample_uv) if has_mask else None
                raw_mask = source_alpha(source_mask[..., 3], ga) if source_mask is not None else source_alpha(alpha, ga)
                if not is_ps and source_mask is not None:
                    raw_mask = np.clip((1.0 - weight) + raw_mask * weight, 0, 1)
                if is_ps:
                    # The source threshold runs after alpha composition. Sample both
                    # lanes at their own UVs before encoding the scalar gate input.
                    base_alpha = alpha if source_mask is not None else raw_mask
                    mask_alpha = raw_mask if source_mask is not None else source_alpha(raw_mask, ga)
                    combined = np.clip(mask_combine(base_alpha, mask_alpha, mode, weight), 0.0, 1.0)
                    noise = scale * combined
                    if dark_edge:
                        gate = baked_gates[i]
                        rate_z = float(ns["mask_rate_initial"][2])
                        rim = np.clip((1.0 - combined - (gate - edge[3])) * rate_z, 0.0, 1.0)
                        rgb *= np.clip(1.0 + rim[..., None] * np.array(edge[:3]), 0.0, 1.0)
                        # Preserve the thin, hard-edged facets at each source phase.
                        cut = np.clip((combined + gate - 1.0) * min(rate_y, 8192.0), 0, 1)
                        coverage = np.clip(base_alpha * cut, 0.0, 1.0)
                        noise = 0.05 + 0.05 * (0.5 - np.sin(np.arcsin(1.0 - 2.0 * coverage) / 3.0))
                    elif pos_edge:
                        gate = baked_gates[i]
                        rate_z = float((ns.get("mask_rate_initial") or [1.0, 1.0, 1.0, 0.0])[2])
                        rim = np.clip((1.0 - combined - (gate - float(edge[3]))) * rate_z, 0.0, 1.0)
                        e_pk = max(1.0, max(float(x) for x in edge[:3]))
                        edge_unit = np.array([max(0.0, float(x)) / e_pk for x in edge[:3]], dtype=np.float32)
                        if ns.get("edge_multiply"):
                            rgb = np.clip(rgb * (1.0 - rim[..., None]) + np.maximum(rgb, edge_unit * 0.85) * rim[..., None], 0.0, 1.0)
                        else:
                            rgb = np.clip(rgb * (1.0 - rim[..., None]) + edge_unit * rim[..., None], 0.0, 1.0)
                else:
                    mask_opacity = np.clip(raw_mask * (1.0 - t1) + t1, 0, 1)
                    # Invert the family's smoothstep to encode the continuous source mask.
                    noise = 0.05 + scale * (0.5 - np.sin(np.arcsin(1.0 - 2.0 * mask_opacity) / 3.0))
                premult = np.sqrt(np.clip(alpha, 0, 1)) if is_ps or (has_mask and mode == 1) or screen_tint else 1.0
                rgba[dst][..., :3] = (np.clip(rgb, 0.0, 1.0) ** 0.70) * np.asarray(premult)[..., None]
                masks[dst][..., :3] = np.clip(noise[..., None], 0.0, 1.0)
                if flow is not None:
                    normal = self._sample_material_lane(r, "normal", f, rate, sample_uv)
                    flow[dst] = normal if normal is not None else [0.5, 0.5, 1.0, 1.0]
            rgb_peak = np.maximum(rgba[..., :3].max(axis=-1), 1e-4)
            vis = (masks[..., 0] > 0.052) & (rgb_peak > 0.04)
            chroma_red = float(np.percentile((rgba[..., 0] / rgb_peak)[vis], 65)) if np.any(vis) else 1.0
            texture_keys = []
            for role, image, normal in (("color", rgba, False), ("mask", masks, False), ("flow", flow, True)):
                if image is None:
                    continue
                fingerprint = (normal, image.shape, hashlib.sha256(np.round(image * 255).astype(np.uint8).tobytes()).digest())
                key = self.lane_keys.get(fingerprint)
                if key is None:
                    self.tex_counter += 1
                    key = f"t{self.tex_counter:03d}_md_{role}"
                    self.textures_meta[key] = vl.save_tex(self.tex_out, key, image, mips="box", is_normal=normal)
                    self.lane_keys[fingerprint] = key
                texture_keys.append(key)
            self.material_atlases[signature] = (tuple(texture_keys), chroma_red)
        tex_tuple, chroma_red = self.material_atlases[signature]
        color_key, mask_key, *flow_keys = tex_tuple
        textures = {"tex1": mask_key, "tex2": color_key, "tex3": color_key, "tex4": flow_keys[0] if flow_keys else color_key}
        rates = ns.get("distortion_rate_initial") or [0, 0]
        normal_rate = ns.get("normal_rate") or [1]
        flow_gain = min(0.15, max(abs(float(v)) for v in rates[:2]) * abs(float(normal_rate[0]))) if has_flow else 0.0
        alpha_gain = 1.4 if r.get("native_esp") == 62 else 2.0
        if is_ps and rate_y >= 1e4:
            # Compensate the native red-dependent alpha for hard source masks.
            alpha_gain *= 2.8 if dark_edge or max(edge[:3]) > 16 else 1.7
        elif has_flow:
            src_rgba = r.get("rgba") or [0, 0, 0, 0]
            narrow_axis_glow = ((r.get("geometry") or {}).get("kind") == "billboard" and
                                matrix_mode_of(r) == "axis_y_to_camera" and
                                float(r.get("height") or 0) > 4 * float(r.get("width") or 1))
            if src_rgba[3] > 1.0 or narrow_axis_glow:
                alpha_gain *= 2.4
        # S[Magic_Dagger] pixel shader multiplies final alpha by lum.r (= tex2.r)!
        # Compensate true blue/indigo/violet chroma (low R/max(RGB)) without inflating dark grayscale wisps.
        alpha_gain /= clamp(chroma_red, 0.12, 1.0)
        statics = vl.magic_dagger_statics([1, 1, 1], 1, [1, 1, 1], 0, 0, alpha_gain,
                                        flow_str=flow_gain / max(cols, rows), flow_spd=0.7,
                                        scrollM=(0, 0), time_scale=1.0)
        statics["float_37"] = (0.05 if is_ps and not dark_edge else 0.10) / 1.05
        mesh["uv"] = (((uv - lo) / span * extent + guard) / np.array([cols*cell, rows*cell])).ravel().tolist()
        steps = [[round(f / (FPS * rate), 5), [round(i % cols / cols, 6), round(i // cols / rows, 6)]]
                 for i, f in enumerate(times)]
        return textures, statics, steps, scale if is_ps and not dark_edge else None

    def _effective_life_frames(self, r: dict[str, Any], event: dict[str, Any], birth_time: float,
                               effect_no: int | None, max_end_time: float,
                               inherited_color: list[float] | None,
                               parent_eval=None) -> float:
        lf = float(r.get("life_frames") or 0.0)
        rate = abs(float((r.get("texture") or {}).get("time_rate_raw", 1.0))) or 1.0
        max_f = min(360.0, max(2.0, (max_end_time - birth_time) * FPS * rate + 2.0))
        if lf > 0:
            max_f = min(max_f, lf)
        tinit = (r.get("texture_initial") or {}).get("color")
        fade_in = float(r.get("color_fade_in_frames") or 0.0)
        cmode = int(r.get("color_mode") or 0)
        fo = float(r.get("color_fade_out_after_frames") or 0.0)
        use_parent_alpha = bool(int((r.get("native_part_flags") or [0, 0])[1]) & 0x10000) and parent_eval is not None
        check_alpha_death = (cmode == 0 or fo > 0 or use_parent_alpha) and not r.get("fixed_plan")
        last_alive = 1.0
        n_steps = int(math.ceil(max_f))
        for f in range(n_steps + 1):
            at = birth_time + f / (FPS * rate)
            alive_stop, sa = stop_state(r.get("move"), event, at, birth_time, effect_no)
            if not alive_stop:
                return max(1.0, float(f))
            p_alpha = parent_eval(at)[1] if use_parent_alpha else 1.0
            if use_parent_alpha and p_alpha <= 0.001:
                return max(1.0, float(f))
            if tinit:
                ts = tex_anim_sample(tinit, float(f), rate)
                if not ts["alive"]:
                    return max(1.0, float(f))
            if check_alpha_death and f > fade_in + 1:
                c = key_color(r, float(f))
                if inherited_color:
                    c = [c[i] * inherited_color[i] for i in range(4)]
                if c[3] * sa * p_alpha < 0.001:
                    return max(1.0, float(f))
            last_alive = float(f)
        # life 0 = the source game ends it at runtime (e.g. on arrow release); without a stop rule it hangs until the move ends.
        if lf <= 0 and not r.get("fixed_plan") and select_stop_rule(event, effect_no, birth_time) is None:
            self.unstopped.setdefault(str(event.get("id") or event.get("profile_id")), set()).add(int(effect_no or 0))
        return max(1.0, last_alive)

    def _relink_blend_str(self, r: dict[str, Any]) -> str:
        bs = (r.get("blend_state") or {}).get("names") or {}
        if bs.get("dest_blend") == "ONE":
            return "add"
        return "alpha"

    def _eval_mask_vcol_alpha(self, r: dict[str, Any], uv: np.ndarray, uv2: np.ndarray,
                              gate_alpha: float, sample_frame: float) -> tuple[np.ndarray, str | tuple]:
        """Project the independent mask onto FLVER alpha at the layer's peak-opacity sample."""
        mtid = r.get("mask_texture_id")
        if not mtid or mtid not in self.relink_textures:
            return np.ones(len(uv), dtype=np.float64), ()
        minit = (r.get("texture_initial") or {}).get("mask")
        p = (r.get("texture") or {}).get("pixel_parameters") or {}
        ns = p.get("native_shader") or {}
        mode, weight = mask_blend(r)
        ps_mask = ns.get("kind") in PS_MASK_KINDS
        if weight < 1e-5 and not ps_mask:
            return np.ones(len(uv), dtype=np.float64), ()

        def sample_channel(tid, init, coords):
            arr, _ = self._get_raw_rgba(tid)
            if init:
                sample = tex_anim_sample(init, sample_frame, 1.0)
                u, v = vl.relink_texture_uv(
                    coords[:, 0], coords[:, 1], *sample["scale"], *sample["offset"], sample["roll"] * 90.0
                )
                sampler = sample["sampler"]
            else:
                u, v = coords.T
                sampler = {}
            return vl.sample_wrap_bilinear(
                arr[..., 3:4].astype(np.float32) / 255.0, u, v,
                wrap_s=int(sampler.get("wrap_s", 0)), wrap_t=int(sampler.get("wrap_t", 0))
            )[:, 0]

        ga = float(p.get("gamma_alpha", 0.0))
        use_uv = uv2 if r.get("native_second_uv") else uv
        ma = source_alpha(sample_channel(mtid, minit, use_uv), ga)
        ctid = r.get("texture_id")
        cinit = (r.get("texture_initial") or {}).get("color")
        ca = sample_channel(ctid, cinit, uv) if ctid in self.relink_textures else np.ones(len(uv))
        combined = mask_combine(ca, ma, mode, weight)
        rate_y = max(0.0, float((ns.get("mask_rate_initial") or [1.0, 1.0])[1]))
        if ps_mask:
            eff = np.clip((combined + gate_alpha - 1.0) * rate_y, 0.0, 1.0)
        elif mode == 0 and weight >= 1.0:
            eff = combined
        elif mode == 1:
            eff = 1.0 + (ma - 1.0) * weight
        else:
            eff = combined / np.maximum(ca, 1.0 / 255.0)
        sig = hashlib.sha256(np.round(np.clip(eff, 0, 1) * 255).astype(np.uint8).tobytes()).hexdigest()
        return np.clip(eff, 0.0, 1.0), sig

    def _build_or_reuse_mesh(self, r: dict[str, Any], gkind: str, gid: str | None,
                             cols: int, rows: int, peak_gate_alpha: float, mask_sample_frame: float,
                             axis_y_cross: bool, is_body_shell: bool, source_uv: bool = False,
                             spring_strip: tuple | None = None) -> tuple[dict[str, Any], tuple, tuple[bool, bool], tuple[float, float]]:
        """Build raw Relink mesh mirrored by C_MIR, with static UV roll/scale/offset & vCol.a mask."""
        flags0 = int((r.get("native_part_flags") or [0, 0])[0])
        flip = (1 if (flags0 & 0x80000) else 0) | (2 if (flags0 & 0x40000) else 0)
        pivot = [float(x) for x in (r.get("pivot") or [0.0, 0.0, 0.0])]

        if spring_strip is not None:
            pos, nrm, uv, uv2, ix, _ = spring_strip
            vcol_a = np.ones(len(pos), dtype=np.float64)
            geom_sig = ("__spring_strip__", hashlib.sha256(np.round(pos, 4).tobytes()).hexdigest())
            pivot = [0.0, 0.0, 0.0]
        elif is_body_shell:
            pos, nrm, uv, ix = make_body_shell_raw()
            uv2 = uv.copy()
            vcol_a = np.ones(len(pos), dtype=np.float64)
            # Soft top & bottom fade on body cylinder
            y_norm = np.clip((pos[:, 1] - 0.18) / 1.35, 0.0, 1.0)
            vcol_a *= np.sin(y_norm * math.pi) ** 0.70
            geom_sig = ("__body_shell__",)
        elif gkind == "projection_volume" and gid and gid in self.relink_geometries:
            pos, nrm, uv, ix = make_projection_quad(self.relink_geometries[gid])
            uv2 = uv.copy()
            vcol_a = np.ones(len(pos), dtype=np.float64)
            geom_sig = ("__proj_quad__", gid)
        else:
            gsrc = self.relink_geometries.get(gid) if gid else None
            if gsrc and gsrc.get("positions"):
                uv_vars = gsrc.get("uv_variants")
                variant = flip if uv_vars else 0
                raw_uv = uv_vars[variant]["uvs"] if uv_vars else gsrc["uvs"]
                raw_uv2 = (uv_vars[variant].get("uvs2") if uv_vars else None) or gsrc.get("uvs2") or gsrc.get("uvs_2") or raw_uv
                pos = np.asarray(gsrc["positions"], dtype=np.float64).reshape(-1, 3).copy()
                mirror = flip if (r.get("native_esp") == 0 and gsrc.get("native_geometry_id") == 300 and (r.get("geometry") or {}).get("native_primitive") in (0, 14)) else 0
                if mirror & 1:
                    pos[:, 0] = -pos[:, 0] - 1.0
                if mirror & 2:
                    pos[:, 1] = -pos[:, 1] - 1.0
                nrm = np.asarray(gsrc["normals"], dtype=np.float64).reshape(-1, 3).copy() if gsrc.get("normals") else None
                uv = np.asarray(raw_uv, dtype=np.float64).reshape(-1, 2).copy()
                uv2 = np.asarray(raw_uv2, dtype=np.float64).reshape(-1, 2).copy()
                raw_ix = gsrc.get("indices") or []
                if len(raw_ix) == 0:
                    ix = np.arange(len(pos), dtype=np.int64)
                else:
                    ix = np.asarray(raw_ix, dtype=np.int64)
                vcol_a = np.ones(len(pos), dtype=np.float64)
                use_vc = bool(r.get("vertex_color") or (r.get("model_motion_plan") or {}).get("vertex_color_enabled"))
                if use_vc:
                    if gsrc.get("colors_u8"):
                        vc = np.asarray(gsrc["colors_u8"], dtype=np.float64).reshape(-1, 4) / 255.0
                        vcol_a *= vc[:, 3]
                    elif gsrc.get("colors"):
                        vc = np.asarray(gsrc["colors"], dtype=np.float64).reshape(-1, 4)
                        vcol_a *= vc[:, 3]
                if nrm is None:
                    nrm = np.tile(np.array([[0.0, 0.0, 1.0]]), (len(pos), 1))
                geom_sig = (gid, variant, mirror, use_vc, tuple(round(x, 4) for x in pivot), axis_y_cross)
            else:
                # Raw unit billboard quad
                pos = np.array([[-0.5, -0.5, 0.0], [0.5, -0.5, 0.0], [0.5, 0.5, 0.0], [-0.5, 0.5, 0.0]], dtype=np.float64)
                nrm = np.array([[0.0, 0.0, 1.0]] * 4, dtype=np.float64)
                uv = np.array([[0.0, 1.0], [1.0, 1.0], [1.0, 0.0], [0.0, 0.0]], dtype=np.float64)
                uv2 = uv.copy()
                ix = np.array([0, 1, 2, 0, 2, 3], dtype=np.int64)
                vcol_a = np.ones(4, dtype=np.float64)
                geom_sig = ("__quad__", tuple(round(x, 4) for x in pivot), axis_y_cross)

        pos = pos + np.asarray(pivot, dtype=np.float64)
        if axis_y_cross:
            pos, nrm, uv, ix = make_crossed_planes_raw(pos, nrm, uv, ix)
            uv2 = np.vstack([uv2, uv2])
            vcol_a = np.concatenate([vcol_a, vcol_a])

        has_mask = bool(r.get("mask_texture_id") and r["mask_texture_id"] in self.relink_textures)
        if has_mask and not source_uv and len(pos) <= 32:
            pos, nrm, uv, uv2, vcol_a, ix = subdivide_quad_grid(pos, nrm, uv, uv2, vcol_a, ix, n_sub=8)

        # Evaluate raw mask into FLVER vertex alpha
        mask_sig = ()
        if not source_uv:
            mask_a, mask_sig = self._eval_mask_vcol_alpha(r, uv, uv2, peak_gate_alpha, mask_sample_frame)
            vcol_a = np.clip(vcol_a * mask_a, 0.0, 1.0)

        # Apply static Relink color UV transform and retain its offset for the live curve.
        # Also honor CLAMP sampler (wrap_s==1 / wrap_t==1) because NR S[A]_Soft_NoLight samples with WRAP/REPEAT!
        cinit = None if source_uv else (r.get("texture_initial") or {}).get("color")
        clamp_zero_u = False
        clamp_zero_v = False
        if cinit:
            cs0 = tex_anim_sample(cinit, 0.0, 1.0)
            sx, sy = cs0["scale"]
            ox, oy = cs0["offset"]
            roll_deg = cs0["roll"] * 90.0
            ws = int(cs0["sampler"].get("wrap_s", 0))
            wt = int(cs0["sampler"].get("wrap_t", 0))
            vel = cinit.get("velocity") or [0.0, 0.0]
            scr_u = abs(float(vel[0])) > 1e-6
            scr_v = abs(float(vel[1])) > 1e-6
            if cols == 1 and rows == 1:
                # For CLAMP axis with negative/shifted offset even while scrolling (e.g. 5660:L14 off=[0,-0.5]),
                # bake mid-life clamped UV into mesh so REPEAT never wraps negative UVs onto [0.5, 1.0]!
                if ws == 1 and scr_u and abs(ox) > 0.05:
                    eff_ox = ox + float(vel[0]) * 6.0
                    clamp_zero_u = True
                else:
                    eff_ox = 0.0 if scr_u else ox
                if wt == 1 and scr_v and abs(oy) > 0.05:
                    eff_oy = oy + float(vel[1]) * 6.0
                    clamp_zero_v = True
                else:
                    eff_oy = 0.0 if scr_v else oy
            else:
                eff_ox = 0.0 if scr_u else ox
                eff_oy = 0.0 if scr_v else oy
            u_t, v_t = vl.relink_texture_uv(uv[:, 0], uv[:, 1], sx, sy, eff_ox, eff_oy, roll_deg)
            if cols == 1 and rows == 1:
                if ws == 1 and (not scr_u or clamp_zero_u):
                    u_t = np.clip(u_t, 0.002, 0.998)
                if wt == 1 and (not scr_v or clamp_zero_v):
                    v_t = np.clip(v_t, 0.002, 0.998)
            uv_sig = (round(sx, 4), round(sy, 4), round(eff_ox, 4), round(eff_oy, 4), round(roll_deg, 2), ws, wt, clamp_zero_u, clamp_zero_v, cols, rows)
        else:
            u_t, v_t = uv[:, 0].copy(), uv[:, 1].copy()
            uv_sig = (1.0, 1.0, 0.0, 0.0, 0.0, 0, 0, False, False, cols, rows)

        # For flipbook atlas on RichModel, map base UV cleanly into cell (0, 0) with 0.5px bilinear guard inset.
        # Preserve negative UV scales (e.g. scale=[1, -1] -> v in [-1, 0]) via seamless integer shift into [0, 1]!
        if not source_uv and (cols > 1 or rows > 1):
            def _wrap_unit_uv(arr: np.ndarray) -> np.ndarray:
                lo, hi = float(arr.min()), float(arr.max())
                span = hi - lo
                if span <= 1.05:
                    sh = math.floor(lo + 1e-5)
                    if hi - sh <= 1.05:
                        return np.clip(arr - sh, 0.0, 1.0)
                if span > 1e-5:
                    return np.clip((arr - lo) / span, 0.0, 1.0)
                return np.clip(np.mod(arr, 1.0), 0.0, 1.0)
            eps_u = 0.004
            eps_v = 0.004
            u_c = _wrap_unit_uv(u_t) * (1.0 - 2.0 * eps_u) + eps_u
            v_c = _wrap_unit_uv(v_t) * (1.0 - 2.0 * eps_v) + eps_v
            uv_out = np.stack([u_c / cols, v_c / rows], axis=-1)
        else:
            uv_out = np.stack([u_t, v_t], axis=-1)

        # Mirror Relink geometry ONCE by C_MIR = diag(-1, 1, 1) into NR FXR local space
        pos_nr = pos.copy()
        pos_nr[:, 0] = -pos_nr[:, 0]
        nrm_nr = nrm.copy()
        nrm_nr[:, 0] = -nrm_nr[:, 0]
        mesh_dict = vl.finalize_mesh(pos_nr, nrm_nr, uv_out, ix, vcol_a)
        baked_uv_offset = (eff_ox, eff_oy) if cinit else (0.0, 0.0)
        return mesh_dict, (geom_sig, uv_sig, mask_sig), (clamp_zero_u, clamp_zero_v), baked_uv_offset

    def _effective_color_alpha(self, r: dict[str, Any], frame: float, inherited_color: list[float] | None,
                               stop_alpha: float, parent_alpha: float = 1.0) -> tuple[list[float], float]:
        """Compute Relink linear RGB and effective opacity at frame f, respecting psMask, edge_color & liveParentAlpha."""
        c = key_color(r, frame)
        if inherited_color:
            c = [c[i] * inherited_color[i] for i in range(4)]
        c[3] *= stop_alpha * parent_alpha
        p = (r.get("texture") or {}).get("pixel_parameters") or {}
        ns = p.get("native_shader") or {}
        ps_mask = ns.get("kind") in PS_MASK_KINDS
        if ps_mask:
            rate = ns.get("mask_rate_initial") or [1.0]
            static_intensity = float(rate[0])
            raw_intensity = ns.get("intensity_initial")
            inten = static_intensity if ns.get("mask_intensity_static") or raw_intensity is None else float(raw_intensity)
            if not ns.get("mask_intensity_static"):
                age_i = max(0.0, frame - float(ns.get("intensity_delay_frames") or 0.0))
                if age_i > 0:
                    inten *= max(0.0, float(ns.get("intensity_decay", 1.0))) ** age_i
                    if abs(inten) < 0.01:
                        inten = 0.0
            gate = max(0.0, c[3])
            # The threshold is applied by the separate mask (or the converted alpha lane).
            eff_a = max(0.0, inten * gate)
        else:
            eff_a = max(0.0, c[3])
        rgb = [max(0.0, c[0]), max(0.0, c[1]), max(0.0, c[2])]
        ec = ns.get("edge_color")
        if ec and len(ec) >= 4:
            ec_rgb = [max(0.0, float(ec[i])) for i in range(3)]
            rate = ns.get("mask_rate_initial") or [1, 1, 1, 0]
            # Estimate the share of the *visible* mask occupied by the edge ramp.
            # Evaluating on the passing interval avoids tinting the entire surface.
            gate = max(0.0, c[3])
            lo = clamp(1.0 - gate)
            mask = np.linspace(lo, 1.0, 9)
            opacity = np.clip((mask + gate - 1.0) * float(rate[1]), 0, 1)
            edge = np.clip((1.0 - mask - (gate - float(ec[3]))) * float(rate[2]), 0, 1)
            w_mix = float(np.dot(edge, opacity) / max(1e-6, opacity.sum()))
            if ns.get("edge_multiply"):
                rgb = [rgb[i] * (1.0 + w_mix * ec_rgb[i]) for i in range(3)]
            else:
                rgb = [rgb[i] * (1.0 - w_mix) + ec_rgb[i] * w_mix for i in range(3)]
        return rgb, eff_a

    def _emit_rich_model_birth(
        self,
        *,
        probe_id: int,
        move_id: str,
        prof_short: str,
        layer_idx: int,
        r: dict[str, Any],
        birth: dict[str, Any],
        birth_time: float,
        rel_delay: float,
        parent_eval,
        event: dict[str, Any],
        effect_no: int | None,
        tae_end: float,
        inherited_color: list[float] | None,
        root_y_fn,
        follows_root: bool,
        follows_traj: bool,
        traj_at_birth: np.ndarray,
        gkind: str,
        gid: str | None,
        axis_y_cross: bool = False,
        is_body_shell: bool = False,
        tag_suffix: str = "",
    ) -> dict[str, Any] | None:
        rate = abs(float((r.get("texture") or {}).get("time_rate_raw", 1.0))) or 1.0
        life_f = self._effective_life_frames(r, event, birth_time, effect_no, tae_end, inherited_color, parent_eval=parent_eval)
        life_s = max(1.0 / FPS, life_f / (FPS * rate))

        # Color texture / flipbook atlas metadata
        tids, _ = self._color_tex_sequence(r)
        if not tids:
            return None
        cols_est, rows_est = choose_atlas_grid(len(tids))
        blend = "add" if is_body_shell else self._relink_blend_str(r)
        sampled_rgba = self._requires_sampled_rgba(r, gkind)
        program = "soft_nolight" if sampled_rgba else self._choose_model_program(r, gkind, is_body_shell)

        # Sample frames across life_f (up to 20 samples + exact start/end)
        n_samp = max(8, min(20, int(math.ceil(life_f)) + 1))
        sample_fs = [life_f * i / (n_samp - 1) for i in range(n_samp)]

        part = r.get("native_part_flags") or [0, 0]
        use_parent_alpha = bool(int(part[1]) & 0x10000)
        child_live_M = (int(r.get("anchor_part", -1)) >= -1) and not (int(part[0]) & 0x6000)
        release_f = float(r.get("release_time_frames") if r.get("release_time_frames") is not None else -1.0)
        has_vat = bool(r.get("vertex_animation_plan"))

        # Compute peak gate alpha for mask vCol.a evaluation
        peak_gate_a = 0.0
        mask_sample_frame = 0.0
        for f in sample_fs:
            t_abs = birth_time + f / (FPS * rate)
            p_a = parent_eval(t_abs)[1] if use_parent_alpha else 1.0
            c = key_color(r, f)
            if inherited_color:
                c = [c[i] * inherited_color[i] for i in range(4)]
            _, stop_alpha = stop_state(r.get("move"), event, t_abs, birth_time, effect_no)
            gate_alpha = c[3] * p_a * stop_alpha
            if gate_alpha > peak_gate_a:
                peak_gate_a = gate_alpha
                mask_sample_frame = f

        # Initialized MOVE & emitter basis (needed before mesh build to check if axis_y_to_camera is vertical)
        em_M = birth_emitter_matrix(r, birth, clear_trans=False)
        init_mv = transform_native_move(r["move"], em_M) if r.get("move") else None
        basis_M = emitter_basis(r, birth)
        b_pos, b_R, b_S = mat4_decompose(basis_M)
        parent_M0, _ = parent_eval(birth_time)
        _, p_R0, _ = mat4_decompose(parent_M0)
        _, mrot0 = motion_sample(init_mv, sample_fs[0], rate, skip_first=True)
        R0_probe = p_R0 @ b_R @ euler_zyx_rad(mrot0)
        is_ribbon = bool(r.get("ribbon_plan") and r["ribbon_plan"].get("available"))
        use_cross = bool(axis_y_cross and not is_ribbon and abs(R0_probe[1, 1]) <= 0.97)
        rib_snap_f = min(max(12.0, life_f * 0.60), 32.0) if is_ribbon else 0.0
        spring_strip = make_spring_strip_raw(r, init_mv, basis_M, parent_eval, birth_time, rate, rib_snap_f) if is_ribbon else None

        # Build / deduplicate raw mesh (needs cols_est, rows_est)
        # Match the source back-face switch for sampled material shells. The
        # inverse-face source mode requires a separate winding conversion.
        cull_back = sampled_rgba and bool(int(part[1]) & 0x80000000) and not bool(int(part[1]) & 2)
        mesh_dict, m_sig_inner, (clamp_zero_u, clamp_zero_v), baked_uv_offset = self._build_or_reuse_mesh(
            r, gkind, gid, cols_est, rows_est, peak_gate_a, mask_sample_frame, use_cross,
            is_body_shell, source_uv=sampled_rgba or program == "magic_dagger",
            spring_strip=spring_strip,
        )

        ordinary = (r.get("native_esp") in (0, 4, 5, 41, 42, 44, 118)) or (r.get("native_esp") is None and gkind in ("billboard", "epb", "native_builtin", "projection_volume"))

        # Check if 3D effect_model is a flat horizontal disc so underground (-0.10m) ground rings aren't buried
        raw_pts_nr = np.asarray(mesh_dict["position"], dtype=np.float64).reshape(-1, 3)

        # Evaluate full transform (respecting release_time_frames & liveParentAlpha), color, UV across life
        pos_nr_list: list[list[float]] = []
        rot_rl_list: list[np.ndarray] = []
        scale_list: list[list[float]] = []
        col_y_list: list[list[float]] = []
        alpha_list: list[float] = []
        gate_list: list[float] = []
        tint_samples = []
        intensity_samples = []
        authored_linear = []
        uv_off_list: list[list[float]] = []
        cinit = (r.get("texture_initial") or {}).get("color")

        root_y0 = root_y_fn(birth_time)
        radiance = self._radiance_at_texture(tids[0])
        shade = ((r.get("texture") or {}).get("pixel_parameters") or {}).get("native_shader") or {}
        edge = shade.get("edge_color") or [0, 0, 0, 0]
        hot_edge = max(edge[:3]) > 16 and not shade.get("edge_multiply")
        screen_tint = shade.get("kind") == "screen_distortion"
        fold_add_alpha = (blend == "add" and not sampled_rgba and program != "magic_dagger")
        for f in sample_fs:
            t_abs = birth_time + f / (FPS * rate)
            if child_live_M:
                sample_t = min(t_abs, birth_time + release_f / (FPS * rate)) if release_f >= 0.0 else t_abs
                parent_M, _ = parent_eval(sample_t)
                p_alpha_raw = parent_eval(t_abs)[1] if use_parent_alpha else 1.0
            else:
                parent_M = parent_M0
                p_alpha_raw = parent_eval(t_abs)[1] if use_parent_alpha else 1.0
            p_alpha = p_alpha_raw if use_parent_alpha else 1.0
            p_pos, p_R, p_S = mat4_decompose(parent_M)

            mp, mrot = motion_sample(init_mv, f, rate, skip_first=True)
            sz = size_sample(r, f)
            if ordinary and not has_vat and not (int(part[1]) & 0x40):
                sz[2] = sz[0] if use_cross else 1.0
            if is_body_shell:
                sz = [1.0, 1.0, 1.0]
                mp = [0.0, 0.0, 0.0]
                mrot = [0.0, 0.0, 0.0]
            # World position in Relink (relative to dmy 900 XZ)
            w_pos = (parent_M @ np.array([mp[0], mp[1], mp[2], 1.0], dtype=np.float64))[:3]
            if not follows_traj:
                w_pos = w_pos + traj_at_birth
            # Add root3D leap height Y when Relink event uses root3D while NR dmy 900 stays on ground Y=0
            w_pos[1] += root_y_fn(t_abs) if follows_root else root_y0
            pos_nr = [-float(w_pos[0]), float(w_pos[1]), float(w_pos[2])]

            if is_ribbon and spring_strip is not None:
                R_rl = np.eye(3, dtype=np.float64)
                ref_w = spring_strip[5]
                w_cur = max(0.05, float(sz[0]) * max(0.1, float(abs(p_S[0]))) / ref_w)
                l_cur = clamp((f + 2.0) / max(4.0, rib_snap_f), 0.20, 1.15)
                sc = [w_cur, l_cur, w_cur]
            else:
                R_rl = p_R @ b_R @ euler_zyx_rad(mrot)
                if matrix_mode_of(r) == "axis_y_to_camera":
                    y = R_rl[:, 1]
                    yn = float(np.linalg.norm(y))
                    if yn > 1e-6:
                        y = y / yn
                        x = np.cross(y, [0.0, 0.0, -1.0])
                        if np.linalg.norm(x) <= 1e-5:
                            x = np.cross(y, [0.0, 1.0, 0.0])
                        x /= np.linalg.norm(x)
                        R_rl = np.column_stack((-x, y, -np.cross(x, y)))
                if gkind == "effect_model" and matrix_mode_of(r) == "native_parent":
                    authored_linear.append(parent_M[:3, :3] @ basis_M[:3, :3] @ euler_zyx_rad(mrot) @ np.diag(sz))
                sc = [max(1e-4, float(sz[i] * abs(p_S[i]) * abs(b_S[i]))) for i in range(3)]

            # Lift projection_volume ground decals (depthTest=false in Relink) & shallow underground flat discs above Y=0
            if gkind == "projection_volume" and -0.20 <= pos_nr[1] < 0.025:
                pos_nr[1] = 0.025
            elif gkind == "effect_model" and -0.20 <= pos_nr[1] < 0.020 and len(raw_pts_nr) > 0:
                R_nr_cur = vl.C_MIR @ R_rl @ vl.C_MIR
                wy = ((raw_pts_nr * np.asarray(sc)) @ R_nr_cur.T)[:, 1] + pos_nr[1]
                if float(wy.max() - wy.min()) < 0.35 and float(wy.max()) < 0.04:
                    pos_nr[1] += (0.028 - float(wy.mean()))

            pos_nr_list.append(pos_nr)
            rot_rl_list.append(R_rl)
            scale_list.append(sc)

            _, sa = stop_state(r.get("move"), event, t_abs, birth_time, effect_no)
            rgb_rl, eff_a = self._effective_color_alpha(r, f, inherited_color, sa, parent_alpha=p_alpha)
            gate = key_color(r, f)[3] * sa * p_alpha * (inherited_color[3] if inherited_color else 1.0)
            gate_list.append(gate)
            if sampled_rgba:
                tint = key_color(r, f)[:3]
                tint_samples.append([v * inherited_color[i] for i, v in enumerate(tint)] if inherited_color else tint)
                intensity_samples.append(eff_a / max(gate, 1e-8))
            if is_body_shell:
                eff_a *= 0.10
            # For additive layers on S[A]_Soft_NoLight, fold eff_a > 1.0 into RGB radiance rather than
            # clamping BC7 UNORM texture alpha * alpha_boost (which bloats thin lightning cores into solid blocks).
            if fold_add_alpha and eff_a > 1.0:
                rgb_rl = [c * eff_a for c in rgb_rl]
                eff_a = 1.0
            # Filmic and Reinhard are nonlinear. Evaluate the transfer after the source texture
            # multiplies the light, then factor that sample back out for the native material.
            if screen_tint:
                # Reference reflectance of the dry test ground, for the original tinted scene-color pass.
                rgb_rl = [rgb * ground for rgb, ground in zip(rgb_rl, (0.19, 0.11, 0.035))]
                radiance = 1.0
            if hot_edge:
                # Hard replacement edges are much hotter than their neighboring fill.
                # Match their highlight color before the nonlinear display transfer.
                rgb_rl = [max(rgb, float(e) * 0.70) for rgb, e in zip(rgb_rl, edge[:3])]
                # The flashing rim covers a fraction of a native shaded pixel on a thin strip.
                coverage = 0.32 if float(r.get("height") or 0) > 5 * float(r.get("width") or 1) else 1.0
                col_y = [c / coverage for c in relink_rgb_to_nr_y(rgb_rl, radiance, blend, max_cap=48.0)]
            else:
                col_y = relink_rgb_to_nr_y(rgb_rl, radiance, blend, max_cap=48.0)
            col_y_list.append(col_y)
            alpha_list.append(eff_a)

            if cinit and cols_est == 1 and rows_est == 1 and cinit.get("active"):
                cs = tex_anim_sample(cinit, f, rate)
                uv_off_list.append([
                    0.0 if clamp_zero_u else float(cs["offset"][0]) - baked_uv_offset[0],
                    0.0 if clamp_zero_v else float(cs["offset"][1]) - baked_uv_offset[1],
                ])
            else:
                uv_off_list.append([0.0, 0.0])

        # Skip completely invisible particles
        peak_eff_a = max(alpha_list)
        if peak_eff_a < 0.002:
            return None

        material_steps = None
        mask_scale = None
        statics = None
        if sampled_rgba:
            textures, material_steps, peak = self._sampled_rgba_material(
                r, mesh_dict, sample_fs, gate_list, tint_samples, intensity_samples, rate, blend
            )
            col_y_list = [peak] * n_samp
            alpha_list = [1.0] * n_samp
            cols, rows = 1, 1
        elif program == "magic_dagger":
            textures, statics, material_steps, mask_scale = self._magic_material(r, mesh_dict, sample_fs, gate_list, rate)
            cols, rows = 1, 1
        else:
            # Register texture with exact Relink color_correction.y, tone_initial, nativeAlpha(c.a), self-psMask cutout,
            # and pre-clamped alpha_boost so NR RGBA16F oColor.a stays strictly <= 1.0 (avoiding negative 1-SRC_ALPHA!).
            cc_y, t0, t1 = self._extract_tex_cc_tone(r)
            p_pix = (r.get("texture") or {}).get("pixel_parameters") or {}
            ns_pix = p_pix.get("native_shader") or {}
            has_mask = bool(r.get("mask_texture_id") and r["mask_texture_id"] in self.relink_textures)
            is_ps_mask = ns_pix.get("kind") in PS_MASK_KINDS
            mode, weight = mask_blend(r)
            ga = float(p_pix.get("gamma_alpha", 0.0))
            rate_y = float((ns_pix.get("mask_rate_initial") or [1.0, 1.0])[1])
            # Use the mean of the active opacity keys, so a one-frame peak does not open the
            # threshold across the whole mesh for the remainder of a decaying self-mask.
            active_gates = [key_color(r, f)[3] for f in sample_fs]
            mean_gate = sum(active_gates) / len(active_gates)
            reference_gate = min(peak_gate_a, mean_gate)
            depth_gate = 1.0
            if is_ps_mask and ns_pix.get("soft_particle") and ns_pix.get("soft_before_threshold"):
                # A self-masked surface near the ground intersects the soft-depth ramp.
                # Account for partial depth before thresholding the surviving ink.
                depth_gate = 0.78
                reference_gate *= depth_gate
            ps_gate = (reference_gate, rate_y, mode, weight, ga) if is_ps_mask and not has_mask else ()
            if ps_gate:
                alpha_tex, _ = self._get_raw_rgba(tids[0])
                hist = np.bincount(alpha_tex[..., 3].ravel(), minlength=256)
                src_alpha = source_alpha(np.linspace(0, 1, 256), ga)
                mask_alpha = mask_combine(src_alpha, source_alpha(src_alpha, ga), mode, weight)
                def coverage(gate):
                    return float(np.dot(hist * src_alpha, np.clip((mask_alpha + gate - 1.0) * rate_y, 0.0, 1.0)))
                ref_coverage = coverage(reference_gate)
                if ref_coverage > 0:
                    alpha_list = [a * coverage(min(peak_gate_a, gate) * depth_gate) / ref_coverage
                                  for a, gate in zip(alpha_list, active_gates)]
                    peak_eff_a = max(alpha_list)
            alpha_boost = min(20.0, peak_eff_a) if peak_eff_a > 1.08 else 1.0
            tkey, cols, rows = self.register_raw_texture(
                tids, color_mode="lin", is_normal=False,
                cc_y=cc_y, tone0=t0, tone1=t1,
                apply_native_alpha=(not has_mask), gamma_alpha=ga, alpha_boost=alpha_boost,
                ps_gate=ps_gate,
                replace_alpha=has_mask and not is_ps_mask and mode == 0 and weight >= 1.0,
                alpha_curve=tuple(p_pix.get("alpha_curve") or ()) if not has_mask else (),
            )
            textures = {"tex0": tkey}
            if alpha_boost > 1.01:
                alpha_list = [a / alpha_boost for a in alpha_list]
        model_sig = (m_sig_inner, program, blend, tuple(textures.items()), cull_back,
                     json.dumps(statics) if statics else "")

        if authored_linear:
            initial = authored_linear[0]
            lengths = np.maximum(np.linalg.norm(initial, axis=0), 1e-5)
            axes = initial / lengths
            if np.max(np.abs(axes.T @ axes - np.eye(3))) > 0.08 and abs(np.linalg.det(initial)) > 1e-6:
                # Rotation after nonuniform inherited scale creates shear before any
                # per-instance size. Keep the source rest shear in the FLVER and
                # carry the remaining rotation and column-length changes in FXR.
                def polar(linear):
                    u, _, vt = np.linalg.svd(linear)
                    if np.linalg.det(u @ vt) < 0:
                        u[:, -1] *= -1
                    return u @ vt

                rest = polar(initial).T @ initial
                rest_nr = vl.C_MIR @ rest @ vl.C_MIR
                pos = np.asarray(mesh_dict["position"]).reshape(-1, 3) @ rest_nr.T
                normals = np.asarray(mesh_dict["normal"]).reshape(-1, 3) @ np.linalg.inv(rest_nr)
                ix = np.asarray(mesh_dict["index"]).reshape(-1, 3)
                if np.linalg.det(rest_nr) < 0:
                    ix = ix[:, [0, 2, 1]]
                new_mesh = vl.finalize_mesh(pos, normals, np.asarray(mesh_dict["uv"]).reshape(-1, 2),
                                            ix.ravel(), np.asarray(mesh_dict["color"]).reshape(-1, 4)[:, 3])
                mesh_dict = new_mesh
                rot_rl_list = [polar(linear) for linear in authored_linear]
                scale_list = [np.maximum(np.linalg.norm(linear, axis=0) / lengths, 1e-4).tolist()
                              for linear in authored_linear]
                model_sig += ("rest_shear", tuple(np.round(rest_nr.ravel(), 5)))

        # Convert uSlot RGB using NR_SOFT_GAIN = 27.84; overflow into rgbScale if > 1.9
        raw_slot = [[c[i] / NR_SOFT_GAIN for i in range(3)] for c in col_y_list]
        max_rgb = max(max(c) for c in raw_slot)
        rgb_scale = 1.0
        if max_rgb > 1.85:
            rgb_scale = max_rgb / 1.85
            raw_slot = [[c[i] / rgb_scale for i in range(3)] for c in raw_slot]

        # Static orientation R_nr_0 = C_MIR @ R_rl_0 @ C_MIR + dynamic 3-axis spin relative to R_nr_0
        R0_rl = rot_rl_list[0]
        R0_nr = vl.C_MIR @ R0_rl @ vl.C_MIR
        model_mode = matrix_mode_of(r)
        camera_orientation = None
        if model_mode == "camera_basis" and (gkind == "billboard" or program == "magic_dagger"):
            camera_orientation = 1
        elif model_mode == "axis_y_to_camera":
            if abs(R0_rl[1, 1]) > 0.97 and (gkind == "billboard" or program == "magic_dagger"):
                camera_orientation = 4
        init_euler_nr = vl.mat_to_euler_yxz_deg(R0_nr)
        R0_nr_T = R0_nr.T
        rel_eulers = []
        for R_rl in rot_rl_list:
            R_nr = vl.C_MIR @ R_rl @ vl.C_MIR
            R_rel = R0_nr_T @ R_nr
            rel_eulers.append(vl.mat_to_euler_yxz_deg(R_rel))
        rel_eulers = unwrap_euler_series(rel_eulers)

        # Check whether translation or spin are actually animated
        p0 = pos_nr_list[0]
        pos_deltas = [[p[i] - p0[i] for i in range(3)] for p in pos_nr_list]
        has_trans = any(max(abs(x) for x in d) > 1e-3 for d in pos_deltas)
        spin_curves: dict[str, list[list[float]]] = {}
        for axis_i, key_name in ((0, "extraSpinCurveX"), (1, "extraSpinCurveY"), (2, "extraSpinCurveZ")):
            vals = [e[axis_i] for e in rel_eulers]
            if max(abs(v) for v in vals) > 0.25:
                spin_curves[key_name] = [[round(sample_fs[k] / (FPS * rate), 5), round(vals[k], 4)] for k in range(n_samp)]

        # Flipbook SteppedProperty keyframes (exact 60Hz transitions)
        uv_step_keys = material_steps
        if uv_step_keys is None and (cols > 1 or rows > 1) and cinit:
            ords = list((r.get("texture_settings") or {}).get("color", {}).get("exported_ordinals") or [])
            ord_to_cell = {int(o): idx for idx, o in enumerate(ords)}
            steps = []
            prev_cell = None
            n_f = int(math.ceil(life_f))
            for f in range(n_f + 1):
                cs = tex_anim_sample(cinit, float(f), rate)
                cell = ord_to_cell.get(int(cs["frame_index"]), min(int(cs["frame_index"]), max(0, len(ords) - 1)))
                if cell != prev_cell:
                    cc = cell % cols
                    rr = cell // cols
                    steps.append([round(f / (FPS * rate), 5), [round(cc / cols, 6), round(rr / rows, 6)]])
                    prev_cell = cell
            if steps:
                uv_step_keys = steps

        frames = []
        for k in range(n_samp):
            t_k = round(sample_fs[k] / (FPS * rate), 5)
            a_k = clamp(alpha_list[k], 0.0, 1.0)
            frames.append({
                "t": t_k,
                "pos": [0.0, 0.0, 0.0],
                "rotation": [0.0, 0.0, 0.0],
                "parentRotation": [0.0, 0.0, 0.0],
                "scale": [round(scale_list[k][i], 5) for i in range(3)],
                "color": [round(raw_slot[k][0], 5), round(raw_slot[k][1], 5), round(raw_slot[k][2], 5), round(a_k, 5)],
                "uvOff": [round(uv_off_list[k][0], 5), round(uv_off_list[k][1], 5)],
            })
            if mask_scale is not None:
                frames[-1]["sc"] = {"float_37": round((0.05 + mask_scale * (1.0 - gate_list[k])) / 1.05, 5)}
        # Ensure clean zero alpha at very end if layer fades out naturally
        if frames[-1]["color"][3] > 0.02 and (r.get("color_mode") == 0 or r.get("color_fade_out_after_frames") or select_stop_rule(event, effect_no, birth_time)):
            frames.append({**frames[-1], "t": round(life_s + 1.0 / FPS, 5), "color": frames[-1]["color"][:3] + [0.0]})
            life_s += 1.0 / FPS

        gkey = self._safe_key(f"p{prof_short}_l{layer_idx:02d}{tag_suffix}")
        owner_key = self.model_sig_to_owner.get(model_sig)
        if owner_key is None:
            mesh_key = f"m_{gkey}"
            self.meshes[mesh_key] = mesh_dict
            self.model_sig_to_owner[model_sig] = gkey
            self.model_sig_to_mesh[model_sig] = mesh_key
            self.model_keys_ordered.append(gkey)
            model_key_ref = None
        else:
            mesh_key = self.model_sig_to_mesh[model_sig]
            model_key_ref = owner_key

        native_block: dict[str, Any] = {
            "type": "model",
            "life": round(life_s, 5),
            "staticOrientationBaked": True,
            "offset": [round(x, 5) for x in p0],
            "rotation": [round(x, 4) for x in init_euler_nr],
            "attachment": 1,
        }
        if abs(rgb_scale - 1.0) > 1e-4:
            native_block["rgbScale"] = round(rgb_scale, 5)
        if has_trans:
            native_block["translation"] = [[round(sample_fs[k] / (FPS * rate), 5), [round(x, 5) for x in pos_deltas[k]]] for k in range(n_samp)]
        native_block.update(spin_curves)
        if camera_orientation is not None:
            native_block["orientation"] = camera_orientation

        g_obj: dict[str, Any] = {
            "key": gkey,
            "kind": f"{move_id}_{prof_short}_L{layer_idx:02d}",
            "sourceTag": f"{prof_short}:L{layer_idx:02d}",
            "program": program,
            "blend": blend,
            "drawOrder": (64 + int(r.get("draw_priority") or 0)) * 1024 + len(self.groups),
            "cullBack": cull_back,
            "mesh": mesh_key,
            "textures": textures,
            "emission": {"delay": round(max(0.0, rel_delay), 5), "duration": 0.0, "rate": 0.0, "cap": 1},
            "native": native_block,
            "frames": frames,
        }
        if statics:
            g_obj["statics"] = statics
        if model_key_ref is not None:
            g_obj["modelKey"] = model_key_ref
        if uv_step_keys is not None:
            g_obj["uvStepKeys"] = uv_step_keys
        self.groups.append(vl.normalize_group(g_obj, len(self.groups)))
        return {"kind": "model", "group": gkey, "delay": round(max(0.0, rel_delay), 5),
                "drawPriority": int(r.get("draw_priority") or 0),
                "materialProgram": "soft_nolight_sampled_rgba" if sampled_rgba else program}

    def _emit_billboard_layer(
        self,
        *,
        probe_id: int,
        move_id: str,
        prof_short: str,
        layer_idx: int,
        r: dict[str, Any],
        birth_time: float,
        rel_delay: float,
        parent_eval,
        event: dict[str, Any],
        effect_no: int | None,
        tae_end: float,
        inherited_color: list[float] | None,
        root_y_fn,
        follows_traj: bool,
        traj_at_birth: np.ndarray,
        mode: str,  # 'esp0_cam' | 'esp41' | 'esp42' | 'esp81'
        tag_suffix: str = "",
    ) -> dict[str, Any] | None:
        rate = abs(float((r.get("texture") or {}).get("time_rate_raw", 1.0))) or 1.0
        tids, _ = self._color_tex_sequence(r)
        if not tids:
            return None
        cc_y, t0, t1 = self._extract_tex_cc_tone(r)
        p_pix = (r.get("texture") or {}).get("pixel_parameters") or {}
        has_mask = bool(r.get("mask_texture_id") and r["mask_texture_id"] in self.relink_textures)
        ga = float(p_pix.get("gamma_alpha", 0.0))
        ns = p_pix.get("native_shader") or {}
        mode_id, weight = mask_blend(r)
        ps_gate = ()
        layered = mode == "esp81" and has_mask and ns.get("kind") in PS_MASK_KINDS
        sum_gate = layered and mode_id == 2 and float(ns["mask_rate_initial"][1]) >= 1e4
        initial_gate = float(r.get("rgba", [1, 1, 1, 1])[3])
        if inherited_color:
            initial_gate *= inherited_color[3]
        if ns.get("kind") in PS_MASK_KINDS and not layered:
            rate_y = float((ns.get("mask_rate_initial") or [1.0, 1.0])[1])
            # The single-slot 603 has no independent mask. The color alpha is the sampling
            # proxy for the cutout, keeping the original silhouette instead of the soft tail.
            peak_gate = float(r.get("rgba", [1, 1, 1, 1])[3])
            ps_gate = (min(peak_gate, 1.0), rate_y, mode_id, weight, ga)
        edge = ns.get("edge_color") or [0, 0, 0, 0]
        rim = (r["mask_texture_id"], ga, initial_gate, float(edge[3])) if sum_gate and edge[3] > 0 else ()
        tkey, cols, rows = self.register_raw_texture(
            tids, color_mode="bb", is_normal=False, cc_y=cc_y, tone0=t0, tone1=t1,
            apply_native_alpha=(not has_mask), gamma_alpha=ga, ps_gate=ps_gate,
            alpha_curve=tuple(p_pix.get("alpha_curve") or ()) if not has_mask else (),
            sum_gate=sum_gate, billboard_rim=rim,
        )
        bb_textures = {"tex1": tkey}
        if layered:
            mask_tid = r["mask_texture_id"]
            bb_textures["tex2"], _, _ = self.register_raw_texture(
                [mask_tid], color_mode="raw", gamma_alpha=ga, billboard_mask=True, sum_gate=sum_gate
            )
        blend = self._relink_blend_str(r)
        life_f = self._effective_life_frames(r, event, birth_time, effect_no, tae_end, inherited_color, parent_eval=parent_eval)
        life_s = max(2.0 / FPS, life_f / (FPS * rate))
        mv = r.get("move") or {}
        em = r.get("emission") or {}
        em_mv = r.get("emitter_move") or {}
        parent_M, _ = parent_eval(birth_time)
        p_pos, p_R, p_S = mat4_decompose(parent_M)
        pscale = float(np.mean(np.abs(p_S)))
        use_parent_alpha = bool(int((r.get("native_part_flags") or [0, 0])[1]) & 0x10000)

        # Compute base position in NR FXR local space
        ep0 = np.array(em_mv.get("position_raw") or [0.0, 0.0, 0.0], dtype=np.float64)
        mp0 = np.array(mv.get("position_raw") or [0.0, 0.0, 0.0], dtype=np.float64)
        w0 = (parent_M @ np.array([ep0[0] + mp0[0], ep0[1] + mp0[1], ep0[2] + mp0[2], 1.0]))[:3]
        if not follows_traj:
            w0 = w0 + traj_at_birth
        w0[1] += root_y_fn(birth_time)
        ppos_nr = [-float(w0[0]), float(w0[1]), float(w0[2])]

        # Color & size curves across particle life (10 normalized points u in [0, 1])
        n_c = 10
        radiance = self._radiance_at_texture(tids[0])
        raw_cols = []
        raw_sizes = []
        raw_rz = []
        for i in range(n_c):
            u = i / (n_c - 1)
            f = u * life_f
            t_abs = birth_time + f / (FPS * rate)
            p_alpha = parent_eval(t_abs)[1] if use_parent_alpha else 1.0
            _, sa = stop_state(mv, event, t_abs, birth_time, effect_no)
            rgb_rl, eff_a = self._effective_color_alpha(r, f, inherited_color, sa, parent_alpha=p_alpha)
            if blend == "add" and eff_a > 1.0:
                rgb_rl = [c * eff_a for c in rgb_rl]
                eff_a = 1.0
            a = clamp(eff_a)
            if layered:
                gate = key_color(r, f)[3] * sa * p_alpha * (inherited_color[3] if inherited_color else 1.0)
                if sum_gate:
                    a *= math.exp(min(0.0, gate - initial_gate))
                    edge_rgb = (ns.get("edge_color") or [0, 0, 0])[:3]
                    if not ns.get("edge_multiply"):
                        # The source's hard, hot rim dominates the tiny visible shards.
                        rgb_rl = [max(rgb, 0.48 * intensity) for rgb, intensity in zip(rgb_rl, edge_rgb)]
                else:
                    a *= clamp(gate / max(0.01, initial_gate)) ** 2
            ref_alpha = a * (0.38 if sum_gate else 0.25) if layered else a
            sz = size_sample(r, f)
            sz_w, sz_h = max(0.0001, sz[0] * pscale), max(0.0001, sz[1] * pscale)
            raw_sizes.append([sz_w, sz_h])
            bb_cap = 180.0 if max(sz_w, sz_h) < 0.12 else 48.0
            if 0.01 < ref_alpha < 0.85 and blend == "alpha":
                cy = []
                for lane in rgb_rl:
                    x = lane * radiance
                    bg = nr_reinhard_inv(relink_hable(ADD_BG_LIN))
                    mixed = nr_reinhard_inv(relink_hable((1.0 - ref_alpha) * ADD_BG_LIN + ref_alpha * x))
                    converted = max(0.0, (mixed - (1.0 - ref_alpha) * bg) / ref_alpha)
                    cy.append(converted / radiance)
            else:
                cy = relink_rgb_to_nr_y(rgb_rl, radiance, blend, max_cap=bb_cap)
            raw_cols.append([cy[0], cy[1], cy[2], a])
            _, rot_r = motion_sample(mv, f, rate, skip_first=True)
            raw_rz.append(-rot_r[2] * RAD2DEG)

        max_a = max(c[3] for c in raw_cols)
        max_rgb = max(max(c[:3]) for c in raw_cols)
        if max_a < 0.003 or max_rgb < 1e-5:
            return None

        # Normalize color curves to [0..1] and carry peak radiance in colorScale (BillboardEx rgbMultiplier)
        # Invert the native billboard transform rgb = (tint / |tint|)^2 * |tint| * colorScale.
        col_scale = max(0.05, max(sum(c[:3]) for c in raw_cols))
        norm_cols = [[math.sqrt(v * sum(c[:3])) / col_scale for v in c[:3]] + [c[3]] for c in raw_cols]
        norm_cols[-1][3] = 0.0  # crisp termination

        # Normalize size curves around mean_size
        base_w = max(s[0] for s in raw_sizes)
        base_h = max(s[1] for s in raw_sizes)
        mean_sz = max(base_w, base_h)
        curves = []
        for i in range(n_c):
            u = round(i / (n_c - 1), 4)
            curves.append({
                "u": u,
                "size": [round(raw_sizes[i][0] / mean_sz, 4), round(raw_sizes[i][1] / mean_sz, 4)],
                "color": [round(x, 4) for x in norm_cols[i]],
                "rotation": [0.0, 0.0, round(raw_rz[i], 3)],
            })

        # Determine emitter shape, count, rate, speed, gravity from Relink mode
        shape_name = "sphere"
        shape_extra: dict[str, Any] = {"radius": 0.05, "emitInside": True}
        speed_range = [0.0, 0.0]
        gravity_nr = 0.0
        spread_ang = 0.0
        em_dur = 0.0
        em_rate = 0.0
        per_emit = 1
        cap = 1
        rot_z_range = [0.0, 0.0]
        sector = None
        life_range = [round(life_s, 5), round(life_s, 5)]
        size_range = [round(mean_sz, 5), round(mean_sz, 5)]
        total_frames = cols * rows
        bb_cols = cols

        if mode == "esp41":
            pl = r["multi_plan"]
            cnt = max(1, int(pl.get("count") or 10))
            width_range = clamp(float(pl.get("source_width_range_ratio") or 0.0))
            eff_mean_sz = max(0.065, mean_sz) if (blend == "add" and mean_sz < 0.065) else mean_sz
            size_range = [round(eff_mean_sz * (1.0 - width_range), 5), round(eff_mean_sz, 5)]
            pb = [abs(float(x)) for x in (pl.get("position_base") or [0.2, 0.2, 0.2])]
            pr = [abs(float(x)) for x in (pl.get("position_range") or [0.0, 0.0, 0.0])]
            box_sz = [max(0.05, (pb[i] + pr[i]) * 2.0) for i in range(3)]
            shape_name = "box"
            shape_extra = {"boxSize": [round(x, 4) for x in box_sz], "emitInside": True}
            cs = float(pl.get("clock_speed") or 1.0)
            sp = [float(x) for x in (pl.get("speed") or [0.0, 0.0, 0.0])]
            sr = [float(x) for x in (pl.get("speed_range") or [0.0, 0.0, 0.0])]
            sp_mag = math.sqrt(sum(x * x for x in sp)) * FPS * cs
            sr_mag = math.sqrt(sum(x * x for x in sr)) * FPS * cs
            speed_range = [round(max(0.0, sp_mag - sr_mag * 0.5), 4), round(sp_mag + sr_mag, 4)]
            grav = pl.get("gravity_source") or [0.0, 0.0, 0.0]
            gravity_nr = round(-float(grav[1]) * (FPS * cs) ** 2, 4)
            spread_ang = 65.0
            per_emit = cnt
            cap = cnt
            rot_z_range = [0.0, 360.0]
            if pl.get("atlas_four_columns"):
                bb_cols = 4
                total_frames = 4
        elif mode == "esp42":
            pl = r["cylinder_plan"]
            cnt = min(180, max(1, int(pl.get("count") or 20)))
            rad = max(0.1, float(pl.get("radius_initial") or 1.0))
            hgt = max(0.05, float(pl.get("height") or 0.2))
            shape_name = "cylinder"
            shape_extra = {"radius": round(rad, 4), "height": round(hgt, 4), "emitInside": True, "direction": 0}
            sp = pl.get("speed") or [0.0, 0.0, 0.0, 0.0]
            v_r = abs(float(sp[2])) * FPS
            v_rng = abs(float(sp[0])) * FPS
            speed_range = [round(max(0.0, v_r), 4), round(v_r + v_rng, 4)]
            gravity_nr = round(-float(pl.get("gravity_y") or 0.0) * (FPS ** 2), 4)
            spread_ang = 35.0
            per_emit = cnt
            cap = cnt
            rot_z_range = [0.0, 360.0]
            if pl.get("atlas_four_columns"):
                bb_cols = 4
                total_frames = 4
        elif mode == "esp81":
            pl = r["fixed_plan"]
            cnt = min(120, max(1, int(pl.get("emission_count") or pl.get("capacity") or 30)))
            edur = float(pl.get("emission_duration_frames") or 0.0)
            if pl.get("repeat_emission"):
                stride = max(1.0, float(pl.get("emission_stride_frames") or 1.0))
                edur = max(edur, min((tae_end - birth_time) * FPS, life_f))
            else:
                stride = 0.0
            pr = [abs(float(x)) for x in (mv.get("position_range_raw") or [0.5, 0.2, 0.5])]
            pdist = int(pl.get("position_distribution") or mv.get("position_distribution") or 0)
            if pdist == 9 and pr[2] > 0.1:
                # The source emits from a partial annular sector, centered in
                # the inherited local plane. Represent it with adjacent native emitters.
                arc = math.radians(pr[2])
                count = min(cnt, max(2, math.ceil(pr[2] / 34.0)))
                radius = (pr[0] * math.sin(arc / max(2, 2*count)) + pr[1]) * pscale
                shape_name = "sphere"
                shape_extra = {"radius": round(max(0.05, radius), 4), "emitInside": True}
                sector = []
                for i in range(count):
                    angle = arc * (i + 0.5) / count
                    local = np.array([pr[0] * math.sin(angle), 0, pr[0] * math.cos(angle)])
                    off = vl.C_MIR @ parent_M[:3, :3] @ local
                    sector.append([round(ppos_nr[j] + float(off[j]), 5) for j in range(3)])
            elif pdist in (1, 7, 8, 9, 10, 11):
                shape_name = "cylinder"
                shape_extra = {"radius": round(max(0.1, pr[0]), 4),
                               "height": round(max(0.05, pr[1] * 2.0), 4),
                               "emitInside": pdist == 1, "direction": 0}
            elif pdist in (2, 5) and max(pr) - min(pr) < 0.001:
                shape_name = "sphere"
                shape_extra = {"radius": round(max(0.01, pr[0]), 4), "emitInside": pdist == 2}
            else:
                shape_name = "box"
                shape_extra = {"boxSize": [round(max(0.05, x * 2.0), 4) for x in pr], "emitInside": True}
            sp = [abs(float(x)) for x in (mv.get("speed_raw") or [0.0, 0.0, 0.0])]
            sr = [abs(float(x)) for x in (mv.get("speed_range_raw") or [0.0, 0.0, 0.0])]
            speed_range = [round(math.hypot(*(max(0, x - delta) for x, delta in zip(sp, sr))) * FPS * rate, 4),
                           round(math.hypot(*(x + delta for x, delta in zip(sp, sr))) * FPS * rate, 4)]
            if pdist == 5:
                # Signed position and speed draws on a sphere use the
                # component RMS, rather than the sum of all extremes.
                speed_range = [0, round(math.sqrt(sum(s*s + d*d/3 for s, d in zip(sp, sr))) * FPS * rate, 4)]
            spread_ang = 55.0
            if stride > 0.0 and edur > 0.0:
                em_dur = edur / (FPS * rate)
                em_rate = FPS * rate / stride
                per_emit = cnt
                cap = max(cnt, int(pl.get("capacity") or cnt))
            elif edur > 1.0:
                em_dur = edur / (FPS * rate)
                em_rate = min(60.0, cnt / max(0.05, em_dur))
                per_emit = max(1, int(round(cnt / max(1.0, em_dur * em_rate))))
                cap = cnt
            else:
                per_emit = cnt
                cap = cnt
            rot_z_range = [0.0, 360.0]
        else:
            # esp0_cam (camera-facing single or burst/periodic billboards like sakura petals, stars, flashes)
            cnt_per = max(1, int(em.get("count") or r.get("count") or 1))
            el = float(em.get("emission_life_frames") or 1.0)
            per_f = float(em.get("period_base_frames") or 0.0)
            if el > 1.5 and per_f >= 1.0:
                em_dur = el / FPS
                em_rate = FPS / max(1.0, per_f)
                per_emit = cnt_per
                cap = min(120, max(cnt_per, int(math.ceil(em_dur * em_rate)) * cnt_per))
            else:
                per_emit = cnt_per
                cap = cnt_per
            pr = [abs(float(x)) for x in (mv.get("position_range_raw") or [0.0, 0.0, 0.0])]
            pdist = int(mv.get("position_distribution") or 0)
            if max(pr) < 1e-4:
                shape_name = "point"
                shape_extra = {}
            elif pdist in (1, 7, 8, 9, 10, 11):
                shape_name = "cylinder"
                shape_extra = {"radius": round(max(0.05, pr[0]), 4), "height": round(max(0.05, pr[1] * 2.0), 4), "emitInside": True, "direction": 0}
            else:
                shape_name = "box"
                shape_extra = {"boxSize": [round(max(0.05, x * 2.0), 4) for x in pr], "emitInside": True}
            sp = [float(x) for x in (mv.get("speed_raw") or [0.0, 0.0, 0.0])]
            sr = [float(x) for x in (mv.get("speed_range_raw") or [0.0, 0.0, 0.0])]
            smag = math.sqrt(sum(x * x for x in sp)) * FPS
            rmag = math.sqrt(sum(x * x for x in sr)) * FPS
            speed_range = [round(max(0.0, smag - rmag * 0.5), 4), round(smag + rmag, 4)]
            acc = mv.get("acceleration_raw") or [0.0, 0.0, 0.0]
            gravity_nr = round(-float(acc[1]) * (FPS ** 2), 4)
            if rmag > 0.05:
                spread_ang = 50.0
            rz0 = -float((mv.get("rotation_raw") or [0.0, 0.0, 0.0])[2])
            rzr = abs(float((mv.get("rotation_range_raw") or [0.0, 0.0, 0.0])[2]))
            rot_z_range = [round(rz0 - rzr, 3), round(rz0 + rzr, 3)]
            if cap == 1:
                life_range = [round(life_s, 5), round(life_s, 5)]
                size_range = [round(mean_sz, 5), round(mean_sz, 5)]

        # Flipbook frameKeys if animated multi-frame sequence
        frame_keys = None
        cinit = (r.get("texture_initial") or {}).get("color")
        if len(tids) > 1 and cinit:
            ords = list((r.get("texture_settings") or {}).get("color", {}).get("exported_ordinals") or [])
            ord_to_idx = {int(o): idx for idx, o in enumerate(ords)}
            fkeys = []
            prev_i = None
            n_f = int(math.ceil(life_f))
            for f in range(n_f + 1):
                cs = tex_anim_sample(cinit, float(f), rate)
                idx = ord_to_idx.get(int(cs["frame_index"]), min(int(cs["frame_index"]), len(tids) - 1))
                if idx != prev_i:
                    fkeys.append([round(f / (FPS * rate), 5), float(idx)])
                    prev_i = idx
            if fkeys:
                frame_keys = fkeys

        gkey = self._safe_key(f"p{prof_short}_l{layer_idx:02d}{tag_suffix}")
        native_block: dict[str, Any] = {
            "type": "billboard",
            "shape": shape_name,
            **shape_extra,
            "life": life_range,
            "size": size_range,
            "speed": speed_range,
            "gravity": gravity_nr,
            "rotation": rot_z_range,
            "color": [1.0, 1.0, 1.0, 1.0],
            "colorScale": round(col_scale, 5),
            "orientation": 1,
            "columns": bb_cols,
            "totalFrames": total_frames,
            "parentPosition": [round(x, 5) for x in ppos_nr],
            "parentRotation": [0.0, 0.0, 0.0],
            "attachment": 0 if cap > 1 else 1,
            "curves": curves,
        }
        if mode == "esp81":
            if layered:
                init = (r.get("texture_initial") or {}).get("mask")
                if init:
                    uv0 = tex_anim_sample(init, 0, rate)
                    scale = uv0["scale"]
                    offsets = [uv0["offset"][i] + (scale[i] - 1.0) * 0.5 for i in range(2)]
                    speed = [x * FPS * rate for x in init["velocity"]]
                    native_block["maskUV"] = [*scale, *offsets, *speed]
                # The native cut works on the product of both opacity inputs.
                # Use a lower cutoff for additive source masks to retain their narrow highlights.
                native_block["alphaThreshold"] = round(255 * (clamp(math.exp(1.0 - initial_gate - 1.30)) if sum_gate else 0.10))
            if (r["fixed_plan"].get("direction_mode") or 0) == 1:
                native_block["stretch"] = True
                native_block["length"] = 1.0
        if spread_ang > 0.1:
            native_block["spreadAngle"] = round(spread_ang, 2)
        if frame_keys:
            native_block["frameKeys"] = frame_keys

        em_block: dict[str, Any] = {
            "delay": round(max(0.0, rel_delay), 5),
            "duration": round(em_dur, 5),
            "rate": round(em_rate, 5),
            "perEmission": per_emit,
            "cap": cap,
        }
        if em_rate <= 0:
            em_block["bursts"] = [{"t": 0.0, "count": per_emit}]

        g_obj = {
            "key": gkey,
            "kind": f"{move_id}_{prof_short}_L{layer_idx:02d}",
            "sourceTag": f"{prof_short}:L{layer_idx:02d}",
            "blend": blend,
            "textures": bb_textures,
            "drawOrder": (64 + int(r.get("draw_priority") or 0)) * 1024 + len(self.groups),
            "emission": em_block,
            "native": native_block,
        }
        self.groups.append(vl.normalize_group(g_obj, len(self.groups)))
        node = {"kind": "billboard", "group": gkey, "delay": round(max(0.0, rel_delay), 5),
                "drawPriority": int(r.get("draw_priority") or 0), "appearance": 604 if layered else 603}
        if sector:
            node["sectorCenters"] = sector
        return node

    def _emit_distortion_layer(
        self,
        *,
        move_id: str,
        prof_short: str,
        layer_idx: int,
        r: dict[str, Any] | None,
        birth_time: float,
        rel_delay: float,
        parent_eval,
        event: dict[str, Any],
        effect_no: int | None,
        tae_end: float,
        root_y_fn,
        follows_traj: bool,
        traj_at_birth: np.ndarray,
        override_cfg: dict[str, Any] | None = None,
        tag_suffix: str = "",
    ) -> dict[str, Any] | None:
        if override_cfg:
            life_s = float(override_cfg.get("life_frames", 18)) / FPS
            sc = list(override_cfg.get("scale", [5.0, 5.0, 5.0]))
            pos = list(override_cfg.get("pos", [0.0, 1.15, 0.4]))
            pos_nr = [-pos[0], pos[1], pos[2]]
            inten = float(override_cfg.get("intensity", 0.010))
            ntex, _, _ = self.register_raw_texture([], color_mode="raw", is_normal=True)
            mtex, _, _ = self.register_raw_texture([], color_mode="raw", is_normal=False)
            frames = [
                {"t": 0.0, "pos": pos_nr, "scale": [sc[0] * 0.4, sc[1] * 0.4, sc[2] * 0.4], "color": [1, 1, 1, 0.0]},
                {"t": round(life_s * 0.2, 5), "pos": pos_nr, "scale": sc, "color": [1, 1, 1, 0.95]},
                {"t": round(life_s, 5), "pos": pos_nr, "scale": [sc[0] * 1.25, sc[1] * 1.25, sc[2] * 1.25], "color": [1, 1, 1, 0.0]},
            ]
        else:
            assert r is not None
            rate = abs(float((r.get("texture") or {}).get("time_rate_raw", 1.0))) or 1.0
            life_f = self._effective_life_frames(r, event, birth_time, effect_no, tae_end, None, parent_eval=parent_eval)
            life_s = max(2.0 / FPS, life_f / (FPS * rate))
            ntid = r.get("normal_texture_id")
            mtid = r.get("mask_texture_id")
            ntex, _, _ = self.register_raw_texture([ntid] if ntid else [], color_mode="raw", is_normal=True)
            mtex, _, _ = self.register_raw_texture([mtid] if mtid else [], color_mode="raw", is_normal=False, use_mask_alpha=True)
            mv = r.get("move") or {}
            g_id = (r.get("geometry") or {}).get("geometry_id")
            g_span = 1.0
            if g_id and g_id in self.relink_geometries and self.relink_geometries[g_id].get("positions"):
                gp = np.asarray(self.relink_geometries[g_id]["positions"], dtype=np.float64).reshape(-1, 3)
                g_span = max(0.5, float(np.max(gp.max(0) - gp.min(0))))
            n_s = 8
            frames = []
            for i in range(n_s):
                f = life_f * i / (n_s - 1)
                t_abs = birth_time + f / (FPS * rate)
                parent_M, _ = parent_eval(t_abs)
                p_pos, _, p_S = mat4_decompose(parent_M)
                ps = float(np.mean(np.abs(p_S))) * g_span
                mp, _ = motion_sample(mv, f, rate, skip_first=True)
                w = (parent_M @ np.array([mp[0], mp[1], mp[2], 1.0]))[:3]
                if not follows_traj:
                    w = w + traj_at_birth
                w[1] += root_y_fn(t_abs)
                sz = size_sample(r, f)
                _, sa = stop_state(mv, event, t_abs, birth_time, effect_no)
                c = key_color(r, f)
                a = clamp(c[3] * sa, 0.0, 1.0)
                if i == n_s - 1:
                    a = 0.0
                frames.append({
                    "t": round(f / (FPS * rate), 5),
                    "pos": [-float(w[0]), float(w[1]), float(w[2])],
                    "scale": [round(max(0.1, sz[0] * ps), 4), round(max(0.1, sz[1] * ps), 4), round(max(0.1, sz[1] * ps), 4)],
                    "color": [1.0, 1.0, 1.0, round(a, 4)],
                })
            ns = ((r.get("texture") or {}).get("pixel_parameters") or {}).get("native_shader") or {}
            distortion = ns.get("distortion_rate_initial") or [0.0, 0.0]
            normal_rate = ns.get("normal_rate") or [1.0]
            inten = min(0.05, max(abs(float(x)) for x in distortion[:2]) * abs(float(normal_rate[0])))

        gkey = self._safe_key(f"p{prof_short}_l{layer_idx:02d}_d{tag_suffix}")
        g_obj = {
            "key": gkey,
            "kind": f"{move_id}_{prof_short}_L{layer_idx:02d}",
            "sourceTag": f"{prof_short}:L{layer_idx:02d}",
            "textures": {"normal": ntex, "mask": mtex},
            "emission": {"delay": round(max(0.0, rel_delay), 5), "duration": 0.0, "rate": 0.0, "cap": 1},
            "native": {"type": "distortion", "life": round(life_s, 5), "intensity": inten},
            "frames": frames,
        }
        self.groups.append(vl.normalize_group(g_obj, len(self.groups)))
        return {"kind": "distortion", "group": gkey, "delay": round(max(0.0, rel_delay), 5)}

    def convert_move(self, mv_cfg: dict[str, Any]):
        move_id = mv_cfg["id"]
        src_path = self.vfx_dir / f"preview/data/relink_source_{move_id}.json.gz"
        assert src_path.is_file(), f"Missing exported Relink source pack: {src_path} (run 'ref' stage first)"
        src = json.loads(gzip.decompress(src_path.read_bytes()).decode("utf-8"))
        self.relink_textures.update(src.get("textures") or {})
        self.relink_geometries.update(src.get("geometries") or {})
        profiles: dict[str, Any] = src.get("profiles") or {}

        # Optional root3D Y & wepHilt (anchor_part=1024) lookup from motion_pair_<move>.json.gz
        mp_path = self.vfx_dir / f"preview/data/motion_pair_{move_id}.json.gz"
        root3d_arr = None
        root_gnd_arr = None
        wep_hilt_arr = None
        mp_fps = FPS
        if mp_path.is_file():
            mp = json.loads(gzip.decompress(mp_path.read_bytes()).decode("utf-8"))
            src_mp = mp.get("src") or {}
            root3d_arr = src_mp.get("root3D")
            root_gnd_arr = src_mp.get("rootGround")
            wep_hilt_arr = src_mp.get("wepHilt")
            mp_fps = float(mp.get("fps") or FPS)

        def lookup_vec3(arr: list[list[float]] | None, t: float) -> np.ndarray:
            if not arr:
                return np.zeros(3, dtype=np.float64)
            n_f = len(arr)
            f = clamp(t * mp_fps, 0.0, n_f - 1.0)
            i0 = int(math.floor(f))
            i1 = min(n_f - 1, i0 + 1)
            u = f - i0
            p0 = np.asarray(arr[i0], dtype=np.float64)
            p1 = np.asarray(arr[i1], dtype=np.float64)
            return p0 * (1.0 - u) + p1 * u

        def make_root_y_fn(event: dict[str, Any]):
            use_r3d = (event.get("anchorMode") == "root3D") or ((event.get("trajectory") or {}).get("originMode") == "root3DAtStart")
            if not use_r3d or not root3d_arr:
                return lambda t: 0.0
            n_f = len(root3d_arr)
            def lookup(t: float) -> float:
                f = clamp(t * mp_fps, 0.0, n_f - 1.0)
                i0 = int(math.floor(f))
                i1 = min(n_f - 1, i0 + 1)
                u = f - i0
                return float(root3d_arr[i0][1] * (1.0 - u) + root3d_arr[i1][1] * u)
            if event.get("trajectory"):
                tr = event["trajectory"]
                y = lookup(float(tr.get("spawnTime", event.get("start", 0))))
                return lambda _t: y
            return lookup

        ev_probe_map: dict[str, int] = self.conv_cfg.get("eventProbeMap") or {}
        tae_by_fxr = {int(ev["fxrId"]): ev for ev in mv_cfg.get("taeSchedule") or []}

        for ev in src.get("timeline") or []:
            ev_id = ev.get("id") or ev.get("profile_id")
            probe_id = ev_probe_map.get(ev_id)
            if probe_id is None:
                continue
            probe_id = int(probe_id)
            tae_ev = tae_by_fxr.get(probe_id) or {"start": float(ev.get("start") or 0.0), "end": float(mv_cfg.get("duration") or 3.0)}
            tae_start = float(tae_ev["start"])
            tae_end = float(tae_ev["end"])
            ev_dur = max(0.25, tae_end - tae_start)
            self.fxr_dur_by_probe[probe_id] = max(self.fxr_dur_by_probe.get(probe_id, 0.0), ev_dur + 0.2)

            traj = ev.get("trajectory")
            root_y_fn = make_root_y_fn(ev)

            def traj_pos_rel(dt: float) -> np.ndarray:
                if not traj:
                    return np.zeros(3, dtype=np.float64)
                sp = np.array(traj.get("startPos") or [0.0, 0.0, 0.0], dtype=np.float64)
                vel = np.array(traj.get("vel") or [0.0, 0.0, 0.0], dtype=np.float64)
                acc = np.array(traj.get("accel") or [0.0, 0.0, 0.0], dtype=np.float64)
                dt = max(0.0, dt)
                return sp + vel * dt + 0.5 * acc * (dt * dt)

            traj_following_nodes: list[dict[str, Any]] = []
            world_static_nodes: list[dict[str, Any]] = []
            visited_calls: set[tuple] = set()

            def root_layer_parent_eval(layer_r: dict[str, Any], cur_depth: int, base_pe):
                if cur_depth == 0 and int(layer_r.get("anchor_part", -1)) == 1024 and wep_hilt_arr:
                    def _wep_eval(t_abs: float, _ev=ev) -> tuple[np.ndarray, float]:
                        t_anc = float(_ev.get("start") or _ev.get("time") or 0.0) if _ev.get("worldFixed") else t_abs
                        delta = lookup_vec3(wep_hilt_arr, t_anc) - lookup_vec3(root_gnd_arr, t_anc)
                        M = root_M_wep.copy()
                        M[:3, 3] += delta
                        return M, 1.0
                    return _wep_eval
                return base_pe

            def visit(profile_id: str, call_id: int, start_time: float, parent_eval,
                      inherited_color: list[float] | None, follows_traj: bool, depth: int = 0,
                      parent_cam_basis: bool = False):
                if depth > 16:
                    return
                prof = profiles.get(profile_id)
                if not prof:
                    return
                prof_short = profile_id.split(":")[-1]
                effect_no = prof.get("effect_no")
                stop_r = select_stop_rule(ev, effect_no, start_time)
                stop_t = float(stop_r["time"]) if stop_r else tae_end

                for layer in prof.get("layers") or []:
                    lidx = int(layer["index"])
                    part = (layer.get("modules") or {}).get("PART", {}).get("fields") or {}
                    pflags = part.get("flags_u32") or [0, 0]
                    if int(pflags[0]) & 0x20000000:
                        continue
                    r_base = layer.get("renderer")
                    l_cid = int((r_base or {}).get("call_id", part.get("call_id_raw", 255)))
                    if l_cid != call_id:
                        continue

                    ov_key = f"{prof_short}:L{lidx:02d}"
                    ov = self.overrides.get(ov_key)
                    esp_id = int(layer.get("esp_id") if layer.get("esp_id") is not None else (r_base or {}).get("native_esp", -1))

                    # Explicit override for non-renderable source layers (e.g. 5660 L02 esp=9 radial blur -> NR Distortion 607)
                    if ov and ov.get("kind") == "distortion_radial_blur":
                        b_t = start_time + float(ov.get("delay_frames", 0)) / FPS
                        node = self._emit_distortion_layer(
                            move_id=move_id, prof_short=prof_short, layer_idx=lidx, r=None,
                            birth_time=b_t, rel_delay=b_t - tae_start, parent_eval=parent_eval,
                            event=ev, effect_no=effect_no, tae_end=tae_end, root_y_fn=root_y_fn,
                            follows_traj=follows_traj, traj_at_birth=traj_pos_rel(b_t - float(ev.get("start") or 0.0)),
                            override_cfg=ov,
                        )
                        if node:
                            (traj_following_nodes if follows_traj else world_static_nodes).append(node)
                            self.report_layers.append({
                                "move": move_id, "probe": probe_id, "layer": ov_key, "esp": esp_id,
                                "status": "override", "nrNode": "Distortion(607)", "group": node["group"],
                                "notes": ov.get("reason", "explicit override"),
                            })
                        continue

                    if not r_base or (not layer.get("renderable") and not layer.get("executable")):
                        self.report_layers.append({
                            "move": move_id, "probe": probe_id, "layer": ov_key, "esp": esp_id,
                            "status": "non_geometric" if esp_id in (8, 20, 26, 51, 103) else "unsupported_in_source",
                            "nrNode": None, "notes": f"esp={esp_id} status={layer.get('status')}",
                        })
                        continue

                    dly_f = float(r_base.get("delay_frames") or 0.0)
                    l_start = start_time + dly_f / FPS
                    if l_start > stop_t + 1e-5:
                        continue
                    until_f = max(0.0, (min(stop_t, tae_end) - l_start) * FPS)
                    eff_parent_eval = root_layer_parent_eval(r_base, depth, parent_eval)

                    # Recursive CALL node (esp=1 or esp=2)
                    if r_base.get("kind") == "relink_native_call_v1":
                        call = r_base.get("call") or {}
                        if call.get("enabled") == 0 or not call.get("profile_id"):
                            continue
                        if call["profile_id"] == profile_id and int(call.get("call_id", 255)) == call_id:
                            continue
                        # Skip surface-material-conditional raycast CALLs (e.g. ray_result_type=9 water splashes on dry ground)
                        if call.get("raycast_mode") and call.get("ray_result_type") is not None:
                            self.report_layers.append({
                                "move": move_id, "probe": probe_id, "layer": ov_key, "esp": esp_id,
                                "status": "surface_conditional_raycast", "nrNode": None,
                                "notes": f"raycast_mode={call.get('raycast_mode')} ray_result_type={call.get('ray_result_type')} (skipped on dry ground)",
                            })
                            continue
                        # Cap infinite periodic CALL chains cleanly to <= 12 wake births
                        rows = create_emission_rows(r_base, until_f, seed=0, max_rows=12)
                        for b_idx, b in enumerate(rows):
                            b_t = l_start + b["frame"] / FPS
                            if b_t > stop_t + 1e-5 and not (int((r_base.get("emitter_move") or {}).get("flags_u32") or 0) & 0x8000):
                                continue
                            # admitBirth check against parent live alpha
                            if eff_parent_eval(b_t)[1] <= 0.001:
                                continue
                            s_r = b["sample"]
                            em_M = birth_emitter_matrix(s_r, b, clear_trans=False)
                            imv = transform_native_move(s_r["move"], em_M) if s_r.get("move") else None
                            b_M = emitter_basis(s_r, b)
                            call_rate = abs(float((s_r.get("texture") or {}).get("time_rate_raw", 1.0))) or 1.0
                            mt = (call.get("model_transform") or {}) if call.get("esp_id") == 2 else {}
                            nmode = int(mt.get("native_mode") or 0) if mt else 0
                            piv_raw = mt.get("pivot_raw") or [0.5, 0.5]
                            post_off = call.get("post_position_offset")
                            s_flags1 = int((s_r.get("native_part_flags") or [0, 0])[1])
                            is_sender2 = (call.get("esp_id") == 2 and not s_r.get("own_model_plan"))
                            lf_c = float(s_r.get("life_frames") or 0.0)
                            c_cmode = int(s_r.get("color_mode") or 0)
                            c_fo = float(s_r.get("color_fade_out_after_frames") or 0.0)

                            def make_call_eval(
                                _pe=eff_parent_eval, _sr=s_r, _imv=imv, _bM=b_M, _bt=b_t, _cr=call_rate,
                                _nm=nmode, _piv=piv_raw, _po=post_off, _sf1=s_flags1, _is2=is_sender2,
                                _lfc=lf_c, _cm=c_cmode, _fo=c_fo, _inh=inherited_color, _eff=effect_no,
                            ):
                                def _eval_at(t_abs: float) -> tuple[np.ndarray, float]:
                                    age_s = max(0.0, t_abs - _bt)
                                    age_f = age_s * FPS * _cr
                                    p_M, p_a = _pe(t_abs)
                                    mp, mrot = motion_sample(_imv, age_f, _cr, skip_first=True)
                                    sz = size_sample(_sr, age_f)
                                    if _nm in (4, 5):
                                        base_M = _bM.copy()
                                        base_M[:3, 3] = np.asarray(mp, dtype=np.float64) + p_M[:3, 3]
                                        M = base_M @ mat4_compose([0.0, 0.0, 0.0], euler_zyx_rad(mrot), sz)
                                    else:
                                        p_use = p_M.copy()
                                        if _sf1 & 0x40000000:
                                            for col_i in range(3):
                                                cl = float(np.linalg.norm(p_use[:3, col_i]))
                                                if cl > 1e-7:
                                                    p_use[:3, col_i] /= cl
                                        base_M = p_use @ _bM
                                        base_M[:3, 3] = (p_use @ np.array([mp[0], mp[1], mp[2], 1.0], dtype=np.float64))[:3]
                                        if _nm == 1:
                                            # Horizontal camera basis facing behind-camera (+Z forward -> camera looks +Z, local +Z = -Z -> Ry(180))
                                            cam_R = np.diag([-1.0, 1.0, -1.0])
                                            scales = [float(np.linalg.norm(base_M[:3, ci])) for ci in range(3)]
                                            base_M[:3, :3] = cam_R @ np.diag(scales)
                                        M = base_M @ mat4_compose([0.0, 0.0, 0.0], euler_zyx_rad(mrot), sz)
                                    dx, dy = float(_piv[0]) - 0.5, float(_piv[1]) - 0.5
                                    if abs(dx) > 1e-6 or abs(dy) > 1e-6:
                                        M = M.copy()
                                        M[:3, 3] += M[:3, 0] * dx + M[:3, 1] * dy
                                    if _po and any(abs(x) > 1e-6 for x in _po):
                                        M = M.copy()
                                        M[:3, 3] += np.asarray(_po, dtype=np.float64)
                                    # Live sender alpha (relink_effect.js lines 601-619)
                                    la = 1.0
                                    if _is2:
                                        alive_st, st_a = stop_state(_sr.get("move"), ev, t_abs, _bt, _eff)
                                        if not alive_st or (_lfc > 0.0 and age_f >= _lfc):
                                            la = 0.0
                                        else:
                                            cc = key_color(_sr, age_f)
                                            if _inh:
                                                cc = [cc[i] * _inh[i] for i in range(4)]
                                            par_a = p_a if (_sf1 & 0x10000) else 1.0
                                            la = float(f32(f32(cc[3] * st_a) * par_a))
                                            if (_cm == 0 or _fo > 0.0) and la < float(f32(0.001)):
                                                la = 0.0
                                    return M, la
                                return _eval_at

                            live_eval = make_call_eval()
                            if call.get("parent_reference"):
                                child_parent_eval = live_eval
                            else:
                                M_snap, _ = live_eval(b_t)
                                child_parent_eval = lambda _t, _M=M_snap, _le=live_eval: (_M, _le(_t)[1])

                            # Child inherits parent's trajectory follow ONLY if call.parent_reference is True
                            child_follows = follows_traj and bool(call.get("parent_reference", False))
                            inh_c = key_color(s_r, 0.0) if call.get("color_inherit") else inherited_color
                            ckey = (call["profile_id"], int(call["call_id"]), round(b_t, 4), depth)
                            if ckey in visited_calls:
                                continue
                            visited_calls.add(ckey)
                            visit(call["profile_id"], int(call["call_id"]), b_t, child_parent_eval, inh_c, child_follows, depth + 1, parent_cam_basis=(nmode == 1))
                        continue

                    # Renderable leaf layer!
                    g = r_base.get("geometry") or {}
                    gkind = str(g.get("kind") or "billboard")
                    gid = g.get("geometry_id")
                    p_pix = (r_base.get("texture") or {}).get("pixel_parameters") or {}
                    ns = p_pix.get("native_shader") or {}
                    sh_kind = str(ns.get("kind") or "common")
                    mm = matrix_mode_of(r_base)
                    gaps: list[str] = []
                    if p_pix.get("color_correction_enabled") and abs(float((p_pix.get("color_correction") or [0, 0])[0])) > 1e-4:
                        gaps.append(f"color_correction_x={p_pix.get('color_correction')[0]}")
                    if p_pix.get("tone_enabled") and any(abs(float(x) - 1.0) > 1e-4 for x in (p_pix.get("tone_decay") or [1, 1])):
                        gaps.append("tone_decay_static_at_t0")
                    if r_base.get("vertex_animation_plan"):
                        gaps.append("vertex_animation_static_mesh")
                    if ns.get("edge_color"):
                        gaps.append("psmask_edge_approx_tint")
                    if r_base.get("mask_texture_id"):
                        gaps.append("independent_mask_baked_at_peak")
                    elif sh_kind in PS_MASK_KINDS:
                        gaps.append("self_mask_representative_gate")
                    if gkind == "projection_volume":
                        gaps.append("projection_volume_as_local_plane")
                    if sh_kind in ("distortion_color", "psmask_edge_distortion_color", "psmask_edge_mul_distortion_color"):
                        gaps.append("normal_uv_warp_single_tex")

                    target_list = traj_following_nodes if follows_traj else world_static_nodes
                    traj_b = traj_pos_rel(l_start - float(ev.get("start") or 0.0))

                    # Native 607's flat billboard reproduces untinted screen refraction (including 3D shockwave shells scaled by g_span).
                    rgb_src = (r_base.get("rgba") or [1, 1, 1])[:3]
                    tinted_screen = sh_kind == "screen_distortion" and max(rgb_src) - min(rgb_src) > 0.1
                    if sh_kind == "screen_distortion" and not tinted_screen:
                        if gkind not in ("billboard", "native_builtin"):
                            gaps.append("world_mesh_screen_refraction_approximated_as_607")
                        s0 = sampled_renderer(r_base, 0)
                        node = self._emit_distortion_layer(
                            move_id=move_id, prof_short=prof_short, layer_idx=lidx, r=s0,
                            birth_time=l_start, rel_delay=l_start - tae_start, parent_eval=eff_parent_eval,
                            event=ev, effect_no=effect_no, tae_end=tae_end, root_y_fn=root_y_fn,
                            follows_traj=follows_traj, traj_at_birth=traj_b,
                        )
                        if node:
                            target_list.append(node)
                            self.report_layers.append({
                                "move": move_id, "probe": probe_id, "layer": ov_key, "esp": esp_id,
                                "geom": gid or gkind, "shader": sh_kind, "status": "auto",
                                "nrNode": "Distortion(607)", "group": node["group"], "gaps": gaps,
                            })
                        continue

                    # Case 2: esp=61 native_host_mesh -> substituted body-hugging cylinder shell with raw Relink texture
                    if gkind == "native_host_mesh" or esp_id == 61:
                        s0 = sampled_renderer(r_base, 0)
                        node = self._emit_rich_model_birth(
                            probe_id=probe_id, move_id=move_id, prof_short=prof_short, layer_idx=lidx,
                            r=s0, birth={"frame": 0.0}, birth_time=l_start, rel_delay=l_start - tae_start,
                            parent_eval=eff_parent_eval, event=ev, effect_no=effect_no, tae_end=tae_end,
                            inherited_color=inherited_color, root_y_fn=root_y_fn, follows_root=True,
                            follows_traj=follows_traj, traj_at_birth=traj_b,
                            gkind=gkind, gid=gid, is_body_shell=True,
                        )
                        if node:
                            target_list.append(node)
                            self.report_layers.append({
                                "move": move_id, "probe": probe_id, "layer": ov_key, "esp": esp_id,
                                "geom": gkind, "shader": sh_kind, "status": "substituted",
                                "nrNode": "RichModel(S[A]_Soft_NoLight:body_shell)", "group": node["group"],
                                "gaps": ["esp61_host_mesh_substituted_with_body_cylinder"] + gaps,
                            })
                        continue

                    # Case 3: Native GPU/Multi particle clouds (esp=41, esp=42, esp=81) -> NR BillboardEx (603)
                    if r_base.get("multi_plan") or r_base.get("cylinder_plan") or r_base.get("fixed_plan"):
                        pmode = "esp41" if r_base.get("multi_plan") else ("esp42" if r_base.get("cylinder_plan") else "esp81")
                        s0 = sampled_renderer(r_base, 0)
                        node = self._emit_billboard_layer(
                            probe_id=probe_id, move_id=move_id, prof_short=prof_short, layer_idx=lidx,
                            r=s0, birth_time=l_start, rel_delay=l_start - tae_start, parent_eval=eff_parent_eval,
                            event=ev, effect_no=effect_no, tae_end=tae_end, inherited_color=inherited_color,
                            root_y_fn=root_y_fn, follows_traj=follows_traj, traj_at_birth=traj_b, mode=pmode,
                        )
                        if node:
                            target_list.append(node)
                            appearance = node.pop("appearance")
                            if appearance == 604:
                                gaps = [gap for gap in gaps if gap != "independent_mask_baked_at_peak"]
                                gaps.append("independent_billboard_mask_604")
                            self.report_layers.append({
                                "move": move_id, "probe": probe_id, "layer": ov_key, "esp": esp_id,
                                "geom": gkind, "shader": sh_kind, "status": "auto",
                                "nrNode": f"BillboardEx({appearance}:{pmode})", "group": node["group"],
                                "gaps": gaps + ["native_gpu_particle_emitter_approximation"],
                            })
                        else:
                            self.report_layers.append({
                                "move": move_id, "probe": probe_id, "layer": ov_key, "esp": esp_id,
                                "geom": gkind, "shader": sh_kind, "status": "no_nr_node",
                                "nrNode": None, "gaps": gaps,
                            })
                        continue

                    # Case 4: Camera-facing billboards (esp=0, camera_basis, no UV scroll, and color alpha isn't opaque-mask-dependent)
                    c_ts = (r_base.get("texture_settings") or {}).get("color") or {}
                    has_scroll = any(abs(float(x)) > 1e-4 for x in (c_ts.get("scroll_source") or [0.0, 0.0]))
                    ctid0 = r_base.get("texture_id")
                    color_opaque_needs_mask = False
                    if ctid0 and ctid0 in self.relink_textures and r_base.get("mask_texture_id"):
                        a_u8, _ = self._get_raw_rgba(ctid0)
                        if int(a_u8[..., 3].min()) > 240:
                            color_opaque_needs_mask = True

                    if (gkind in ("billboard", "native_builtin") and mm == "camera_basis" and not tinted_screen
                            and not has_scroll and not color_opaque_needs_mask):
                        s0 = sampled_renderer(r_base, 0)
                        if r_base.get("mask_texture_id"):
                            gaps.append("billboard603_single_tex_no_mask")
                        node = self._emit_billboard_layer(
                            probe_id=probe_id, move_id=move_id, prof_short=prof_short, layer_idx=lidx,
                            r=s0, birth_time=l_start, rel_delay=l_start - tae_start, parent_eval=eff_parent_eval,
                            event=ev, effect_no=effect_no, tae_end=tae_end, inherited_color=inherited_color,
                            root_y_fn=root_y_fn, follows_traj=follows_traj, traj_at_birth=traj_b, mode="esp0_cam",
                        )
                        if node:
                            target_list.append(node)
                            self.report_layers.append({
                                "move": move_id, "probe": probe_id, "layer": ov_key, "esp": esp_id,
                                "geom": gid or gkind, "shader": sh_kind, "status": "auto",
                                "nrNode": "BillboardEx(603)", "group": node["group"], "gaps": gaps,
                            })
                        continue

                    # Keep the source surface and select the native material and facing mode.
                    axis_cross = False
                    if mm == "axis_y_to_camera" and gkind in ("billboard", "native_builtin"):
                        axis_cross = True
                        gaps.append("axis_y_billboard_orientation_approximation")
                    elif mm == "camera_basis" and gkind == "epb" and self._choose_model_program(r_base, gkind, False) != "magic_dagger":
                        gaps.append("camera_basis_epb_3d_oriented")

                    rows = create_emission_rows(r_base, until_f, seed=0, max_rows=18)
                    emitted_groups = []
                    programs = set()
                    follows_root = not (int(pflags[0]) & 0x6000) and int(r_base.get("anchor_part", -1)) >= -1
                    for b_idx, b in enumerate(rows):
                        b_t = l_start + b["frame"] / FPS
                        if b_t > stop_t + 1e-5 and not (int((r_base.get("emitter_move") or {}).get("flags_u32") or 0) & 0x8000):
                            continue
                        if (depth > 0 and int(r_base.get("anchor_part", -1)) >= -1) or (int((r_base.get("native_part_flags") or [0, 0])[1]) & 0x10000):
                            if eff_parent_eval(b_t)[1] <= 0.001:
                                continue
                        node = self._emit_rich_model_birth(
                            probe_id=probe_id, move_id=move_id, prof_short=prof_short, layer_idx=lidx,
                            r=b["sample"], birth=b, birth_time=b_t, rel_delay=b_t - tae_start,
                            parent_eval=eff_parent_eval, event=ev, effect_no=effect_no, tae_end=tae_end,
                            inherited_color=inherited_color, root_y_fn=root_y_fn, follows_root=follows_root,
                            follows_traj=follows_traj, traj_at_birth=traj_pos_rel(b_t - float(ev.get("start") or 0.0)),
                            gkind=gkind, gid=gid, axis_y_cross=axis_cross,
                            tag_suffix=(f"_{b_idx}" if len(rows) > 1 else ""),
                        )
                        if node:
                            target_list.append(node)
                            emitted_groups.append(node["group"])
                            programs.add(node.pop("materialProgram"))
                    if tinted_screen:
                        gaps.append("tinted_refraction_sampled_against_reference_ground")
                    if "magic_dagger" in programs or "soft_nolight_sampled_rgba" in programs:
                        gaps = [g for g in gaps if g not in ("independent_mask_baked_at_peak", "self_mask_representative_gate", "normal_uv_warp_single_tex")]
                    if "magic_dagger" in programs:
                        gaps.append("native_mask_and_color_with_sampled_uv_channels")
                    if "soft_nolight_sampled_rgba" in programs:
                        gaps.append("sampled_source_rgba_phases")
                    self.report_layers.append({
                        "move": move_id, "probe": probe_id, "layer": ov_key, "esp": esp_id,
                        "geom": gid or gkind, "shader": sh_kind, "status": "auto" if emitted_groups else "no_nr_node",
                        "nrNode": f"RichModel({'+'.join(sorted(programs))})x{len(emitted_groups)}" if emitted_groups else None,
                        "groups": emitted_groups, "gaps": gaps,
                    })

            # Build root event transform (relink_effect.js lines 760-764: scale, offset, native_object_transform)
            root_M = mat4_identity()
            ev_sc = ev.get("scale")
            if isinstance(ev_sc, (int, float)) and abs(float(ev_sc) - 1.0) > 1e-6:
                root_M[:3, :3] *= float(ev_sc)
            elif isinstance(ev_sc, (list, tuple)) and len(ev_sc) >= 3:
                root_M[:3, :3] = root_M[:3, :3] @ np.diag([float(ev_sc[0]), float(ev_sc[1]), float(ev_sc[2])])
            root_M_wep = root_M.copy()
            for off_key in ("offset", "position"):
                ev_off = ev.get(off_key)
                if ev_off:
                    root_M[:3, 3] += np.asarray(ev_off, dtype=np.float64)
                    root_M_wep[:3, 3] += np.asarray(ev_off, dtype=np.float64)
            if ev.get("anchorOffset"):
                root_M[:3, 3] += np.asarray(ev["anchorOffset"], dtype=np.float64)
            tr = ev.get("native_object_transform")
            if tr:
                tr_R = euler_zyx_rad([float(x) * DEG2RAD for x in (tr.get("rotation_degrees") or [0.0, 0.0, 0.0])])
                tr_s = float(tr.get("scale", 1.0))
                tr_M = mat4_compose(tr.get("offset") or [0.0, 0.0, 0.0], tr_R, [tr_s, tr_s, tr_s])
                root_M = tr_M @ root_M
                root_M_wep = tr_M @ root_M_wep

            ev_start = float(ev.get("start") or ev.get("time") or 0.0)
            visit(ev["profile_id"], int(ev.get("call_id", 255)), ev_start, (lambda _t, _M=root_M: (_M, 1.0)), ev.get("native_parent_rgba"), bool(traj), 0)

            # Sort emitted FXR nodes by Relink draw_priority ascending so higher-priority layers (e.g. 1000:L05 prio=30)
            # render cleanly on top of lower-priority layers (e.g. 1000:L08 prio=0)
            traj_following_nodes.sort(key=lambda n: int(n.get("drawPriority") or 0))
            world_static_nodes.sort(key=lambda n: int(n.get("drawPriority") or 0))
            for lst in (traj_following_nodes, world_static_nodes):
                for n in lst:
                    n.pop("drawPriority", None)

            probe_nodes = self.fxr_nodes_by_probe.setdefault(probe_id, [])
            if traj and traj_following_nodes:
                # Wrap trajectory-following layers in a single NR NodeTranslation group (e.g. Xian 36 m/s x 0.50 s)
                sp = np.array(traj.get("startPos") or [0.0, 0.0, 0.0], dtype=np.float64)
                vel = np.array(traj.get("vel") or [0.0, 0.0, 0.0], dtype=np.float64)
                t_dur = max(0.05, ev_dur)
                p0_nr = [-float(sp[0]), float(sp[1]), float(sp[2])]
                p1_nr = [-float(sp[0] + vel[0] * t_dur), float(sp[1] + vel[1] * t_dur), float(sp[2] + vel[2] * t_dur)]
                probe_nodes.append({
                    "kind": "group",
                    "duration": round(t_dur + 0.15, 5),
                    "delay": round(max(0.0, ev_start - tae_start), 5),
                    "attachment": 1,
                    "translation": [[0.0, p0_nr], [round(t_dur, 5), p1_nr]],
                    "children": traj_following_nodes,
                })
            else:
                probe_nodes.extend(traj_following_nodes)
            probe_nodes.extend(world_static_nodes)

    def build_all(self):
        for mv in self.cfg.get("moves") or []:
            self.convert_move(mv)

        # Build probes list & fxrDefs (including combined F6 probes)
        probes_cfg = self.conv_cfg.get("probes") or []
        fxr_defs: dict[str, Any] = {}
        tae_by_move = {mv["id"]: mv.get("taeSchedule") or [] for mv in self.cfg.get("moves") or []}

        for p in probes_cfg:
            pid = int(p["id"])
            if p.get("combinedMove"):
                mv_id = p["combinedMove"]
                sched = tae_by_move.get(mv_id) or []
                children = []
                max_end = 0.5
                for ev in sched:
                    sub_id = int(ev["fxrId"])
                    st = float(ev["start"])
                    en = float(ev["end"])
                    max_end = max(max_end, en)
                    sub_nodes = self.fxr_nodes_by_probe.get(sub_id) or []
                    if sub_nodes:
                        children.append({
                            "kind": "group",
                            "duration": round(max(0.2, en - st + 0.25), 5),
                            "delay": round(st, 5),
                            "attachment": 1,
                            "children": sub_nodes,
                        })
                fxr_defs[str(pid)] = {"dur": round(max_end + 0.4, 5), "terminationFade": 0.12, "includeInPreview": False, "nodes": children}
            else:
                nodes = self.fxr_nodes_by_probe.get(pid) or []
                dur = round(self.fxr_dur_by_probe.get(pid, 1.5), 5)
                fxr_defs[str(pid)] = {"dur": dur, "terminationFade": 0.12, "includeInPreview": True, "nodes": nodes}

        # Allocate sequential IDs starting from configured bases (reusing existing reserved blocks first!)
        id_cfg = self.conv_cfg.get("idAllocation") or {}
        model_id_base = int(id_cfg.get("modelIdBase", 99541))
        mat_member_base = int(id_cfg.get("matMemberBase", 917421))
        tex_id_base = int(id_cfg.get("textureIdBase", 99681))
        fxr_member_base = int(id_cfg.get("fxrMemberBase", 99821))
        reslist_member_base = int(id_cfg.get("resListMemberBase", 499821))

        reserved_models = {mkey: (model_id_base + i, mat_member_base + i) for i, mkey in enumerate(self.model_keys_ordered)}
        reserved_textures = {tkey: tex_id_base + i for i, tkey in enumerate(self.textures_meta.keys())}
        reused = id_cfg.get("textureReservationReport")
        if reused:
            report_path = (self.vfx_dir / reused).resolve()
            if not report_path.is_relative_to(self.vfx_dir.resolve()):
                raise ValueError("Texture reservation report must be within the VFX workspace")
            report = json.loads(report_path.read_text(encoding="utf-8-sig"))
            expected_task = self.cfg.get("taskId", self.work_root.name)
            if report.get("status") != "PASS" or not report.get("committed") or report.get("taskId") != expected_task:
                raise ValueError("Expected an approved texture reservation report for this task")
            pools = {"a": [], "n": []}
            for result in report["results"]:
                reservation = result.get("reservation") or {}
                if result.get("namespace") != "SfxTexture" or reservation.get("start") != reservation.get("end"):
                    continue
                tid = reservation["start"]
                for suffix, pool in pools.items():
                    if reservation.get("meaning") == f"s{tid}_{suffix}.tpf":
                        pool.append(tid)
            slots = {suffix: iter(sorted(set(pool))) for suffix, pool in pools.items()}
            reserved_textures = {}
            for tkey, meta in self.textures_meta.items():
                suffix = "n" if meta.get("normal") else "a"
                tid = next(slots[suffix], None)
                if tid is None:
                    raise ValueError(f"Insufficient reserved {suffix} texture slots for {tkey}")
                reserved_textures[tkey] = tid

        plan, id_req = vl.build_plan_and_id_requests(
            task_id=self.cfg.get("taskId", self.work_root.name),
            component_id=self.conv_cfg.get("componentId", f"{self.work_root.name}-Vfx"),
            package_id=self.conv_cfg.get("packageId", f"{self.work_root.name}-Test"),
            isolated_save_ext=self.conv_cfg.get("isolatedSaveExtension", "nrm1124"),
            mat_prefix=self.conv_cfg.get("matPrefix", "nrm_xs_"),
            probes=[{"id": int(p["id"]), "label": p["label"], "kind": p["kind"]} for p in probes_cfg],
            reserved_models=reserved_models,
            reserved_textures=reserved_textures,
            textures_meta=self.textures_meta,
            fxr_member_base=fxr_member_base,
            reslist_member_base=reslist_member_base,
            req_prefix=self.conv_cfg.get("reqPrefix", "nrmxs"),
            purpose=self.conv_cfg.get("purpose", "Universal 1:1 Relink->NR SFX/MATBIN port"),
            consumers=self.conv_cfg.get("consumers", ["F6:ManualVfxProbe"]),
        )

        spec = {
            "version": 3,
            "converter": "vfx_convert_relink.py",
            "textures": self.textures_meta,
            "meshes": self.meshes,
            "groups": self.groups,
            "fxrDefs": fxr_defs,
        }

        self.spec_dir.mkdir(parents=True, exist_ok=True)
        (self.spec_dir / "spec.json").write_text(json.dumps(spec), encoding="utf-8")
        pack_dir = self.vfx_dir / "pack"
        pack_dir.mkdir(parents=True, exist_ok=True)
        (pack_dir / "plan.json").write_text(json.dumps(plan, ensure_ascii=False, indent=2), encoding="utf-8")
        (pack_dir / "id-request.json").write_text(json.dumps(id_req, ensure_ascii=False, indent=2), encoding="utf-8")

        # Coverage & Gap Report
        by_status: dict[str, int] = {}
        for row in self.report_layers:
            st = row["status"]
            by_status[st] = by_status.get(st, 0) + 1
        report = {
            "converter": "vfx_convert_relink.py",
            "summary": {
                "totalLayerEntries": len(self.report_layers),
                "byStatus": by_status,
                "uniqueModels": len(reserved_models),
                "uniqueTextures": len(reserved_textures),
                "totalGroups": len(self.groups),
                "probes": len(probes_cfg),
                "modelIdRange": [model_id_base, model_id_base + len(reserved_models) - 1] if reserved_models else [],
                "matMemberRange": [mat_member_base, mat_member_base + len(reserved_models) - 1] if reserved_models else [],
                "textureIdRange": [min(reserved_textures.values()), max(reserved_textures.values())] if reserved_textures else [],
            },
            "unstoppedInfiniteLayers": {k: sorted(v) for k, v in sorted(self.unstopped.items())},
            "overrides": self.overrides,
            "layers": self.report_layers,
        }
        (self.vfx_dir / "analysis").mkdir(parents=True, exist_ok=True)
        (self.vfx_dir / "analysis/r3-converter-report.json").write_text(
            json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8"
        )
        print(f"CONVERT_OK: layers={len(self.report_layers)} ({by_status}), groups={len(self.groups)}, "
              f"uniqueModels={len(reserved_models)} ({report['summary']['modelIdRange']}), "
              f"uniqueTextures={len(reserved_textures)} ({report['summary']['textureIdRange']})")
        for ev_id, effects in report["unstoppedInfiniteLayers"].items():
            print(f"WARN no stopRules: {ev_id} effects {effects} have life 0 and hang until the move ends")


def main():
    ap = argparse.ArgumentParser(description="Universal 1:1 Relink->NR VFX auto-converter.")
    ap.add_argument("--work", type=Path, required=True, help="Task workspace root (<WORK>, containing vfx/vfx.json)")
    args = ap.parse_args()
    w = args.work.resolve()
    if (w / "vfx.json").is_file() and not (w / "vfx/vfx.json").is_file():
        w = w.parent
    RelinkToNrConverter(w).build_all()


if __name__ == "__main__":
    main()
