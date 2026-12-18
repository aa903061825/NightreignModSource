"""Build native NR VFX specification, source-derived PNG textures, 21 native FLVER meshes,
and material mappings for the Relink example (pl1400):
  - Move 1: Xian (纤月 3~6 蝶, 3466_6 -> 3467 -> 3468_0, 5472 + 5473 + 3x 5480/5481/5482 -> 1000)
  - Move 2: Setsuna (刹那 Lv3 满蓄, 3480 -> 3482 -> 3484 -> 348c_3, 5600 + 5620 + 5640 + 5680->5660 + 1992)

Uses the common SkillPort VFX builder.
"""
from __future__ import annotations

import gzip
import json
import math
import sys
from pathlib import Path
import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-SkillPort/vfx"))
from vfx_lib import (
    C_MIR,
    RelinkAssetLoader,
    bb_curves,
    blur_arr,
    build_plan_and_id_requests,
    damped_spin_samples,
    env_in_out,
    euler_zyx_mat,
    finalize_mesh,
    magic_dagger_statics,
    make_cylinder_mesh,
    make_disk_mesh,
    make_frames,
    make_quad_mesh,
    mat_to_euler_yxz_deg,
    normalize_group,
    radial_mask,
    relink_color_correction,
    relink_exp_fade,
    relink_texture_uv,
    sample_wrap_bilinear,
    save_tex,
    srgb_to_lin,
    transform_relink_mesh,
)

TASK_ROOT = Path(__file__).resolve().parents[1]
VFX_DIR = TASK_ROOT / "vfx"
SPEC_DIR = VFX_DIR / "preview/spec/v1"
TEX_OUT = SPEC_DIR / "tex"
PACK_DIR = VFX_DIR / "pack"
TEX_OUT.mkdir(parents=True, exist_ok=True)
PACK_DIR.mkdir(parents=True, exist_ok=True)

loader = RelinkAssetLoader("pl1400")

# Load exported Xian motion to get exact Relink _900 jump height Y(t) for NR vertical compensation
mot_xian = json.loads(gzip.decompress((VFX_DIR / "preview/data/motion_pair_xian.json.gz").read_bytes()))
XIAN_ROOT3D_Y = [float(p[1]) for p in mot_xian["src"]["root3D"]]


def xian_y_at(t_sec: float) -> float:
    f = max(0.0, min(len(XIAN_ROOT3D_Y) - 1, t_sec * 60.0))
    i0 = int(math.floor(f))
    i1 = min(len(XIAN_ROOT3D_Y) - 1, i0 + 1)
    u = f - i0
    return XIAN_ROOT3D_Y[i0] * (1.0 - u) + XIAN_ROOT3D_Y[i1] * u


def xian_jump_translation(t_start: float, base_pos: list[float], dur: float = 0.65, step_f: int = 2) -> list[list]:
    """Build exact NodeTranslation [[local_t, [x, y + root3D_y(t_start + local_t), z]], ...] for Xian airborne slashes."""
    n_f = int(math.ceil(dur * 60.0))
    pts = []
    for f in range(0, n_f + 1, step_f):
        lt = round(f / 60.0, 5)
        y = base_pos[1] + xian_y_at(t_start + lt)
        pts.append([lt, [round(base_pos[0], 5), round(y, 5), round(base_pos[2], 5)]])
    if pts[-1][0] < dur - 1e-4:
        pts.append([round(dur, 5), [round(base_pos[0], 5), round(base_pos[1] + xian_y_at(t_start + dur), 5), round(base_pos[2], 5)]])
    return pts


def l09_parent_alpha(t_sec: float) -> float:
    """Exact 1022 L09 / 5660 L23 live parent alpha: time_rate=0.8 (48Hz), hold f<=7, then 0.30^(f-7)."""
    f = t_sec * 48.0
    if f <= 7.0:
        return 1.0
    val = 0.30 ** (f - 7.0)
    return 0.0 if val < 0.002 else float(val)


def native_size_add_mul(u: float, life: float, init_val: float, add_v: float, mul_v: float) -> float:
    """Exact Relink frame-by-frame size evolution: v_f = init + sum_{k=0..f-1} add * mul^k."""
    f = max(0.0, u * life * 60.0)
    if abs(mul_v - 1.0) < 1e-5:
        return init_val + add_v * f
    return init_val + add_v * (1.0 - (mul_v ** f)) / max(1e-6, 1.0 - mul_v)


def stex(key: str, arr: np.ndarray, mips: str = "box", is_normal: bool = False):
    return save_tex(TEX_OUT, key, arr, mips=mips, is_normal=is_normal)


# =====================================================================================
# 1. GENERATE 34 SOURCE-DERIVED CEL TEXTURES (direct from Relink effects pack!)
# =====================================================================================
print("=== 1. Generating 34 source-derived cel textures ===")
textures: dict[str, dict] = {}
S512 = 512
yy512, xx512 = np.mgrid[:S512, :S512]
u512 = (xx512 + 0.5) / S512
v512 = (yy512 + 0.5) / S512

# --- 1A. Core 1022 / 5660 slash textures (11, exact Kyoka calibrated formulas) ---

# 1 & 2. t_slash_core & t_slash_spark (512x512 3-band split-V atlas: L00/L14 + L08/L15 + optical halo)
gy_c, gx_c = np.mgrid[:160, :512]
u_c, v_c = (gx_c + 0.5) / 512.0, (gy_c + 0.5) / 160.0

a00_raw = loader.load_rgba("effect/texture/172/linkatk_core_slash_tu_0000.texture")
u00, v00_s = relink_texture_uv(u_c, v_c, 1.0, 1.0, 0.0, -0.5, 180.0)
a00 = sample_wrap_bilinear(a00_raw, u00, v00_s, wrap_s=1, wrap_t=1)
lum00 = relink_color_correction(srgb_to_lin(a00[:, :, :3]), 1.0)[:, :, 0]
al00 = np.clip(a00[:, :, 3] * 1.32, 0.0, 1.0)
body00 = np.clip((lum00 ** 1.18) * (al00 ** 1.18), 0.0, 1.0)
core00 = np.clip((body00 - 0.22) / 0.62, 0.0, 1.0) ** 1.05
band_l00 = np.stack([
    np.clip((0.92 + 0.08 * core00) * body00, 0, 1),
    np.clip((0.74 + 0.26 * core00) * body00, 0, 1),
    np.clip((0.96 + 0.04 * core00) * body00, 0, 1),
    body00,
], axis=-1)

a08_raw = loader.load_rgba("effect/texture/006/029_sparktex01_kd.texture")
u08, v08_s = relink_texture_uv(u_c, v_c, 1.0, 1.7, 0.0, 0.0, 0.0)
a08 = sample_wrap_bilinear(a08_raw, u08, v08_s, wrap_s=1, wrap_t=1)
lum08 = relink_color_correction(srgb_to_lin(a08[:, :, :3]), 1.0)[:, :, 0]
al08_raw = np.clip(a08[:, :, 3] * (lum08 ** 1.00) * 1.28, 0.0, 1.0)
al08 = np.clip((al08_raw - 0.16) / 0.72, 0.0, 1.0) ** 1.32
core08 = np.clip((al08 - 0.22) / 0.62, 0.0, 1.0) ** 1.05
band_l08 = np.stack([
    np.clip((0.92 + 0.08 * core08) * al08, 0, 1),
    np.clip((0.74 + 0.26 * core08) * al08, 0, 1),
    np.clip((0.96 + 0.04 * core08) * al08, 0, 1),
    al08,
], axis=-1)

halo_u = np.exp(-((u_c - 0.50) / 0.43) ** 2) * np.clip(np.minimum(u_c, 1.0 - u_c) / 0.10, 0.0, 1.0)
halo_v = (np.sin(np.pi * v_c) ** 0.50) * np.clip(np.minimum(v_c, 1.0 - v_c) / 0.06, 0.0, 1.0)
halo_a = np.clip(0.28 * halo_u * halo_v, 0.0, 1.0)
band_halo = np.stack([
    np.clip(0.165 * halo_a, 0, 1),
    np.clip(0.095 * halo_a, 0, 1),
    np.clip(0.96 * halo_a, 0, 1),
    halo_a,
], axis=-1)

core_atlas = np.zeros((512, 512, 4), dtype=np.float32)
core_atlas[0:160, :, :] = band_l00
core_atlas[176:336, :, :] = band_l08
core_atlas[352:512, :, :] = band_halo
textures["t_slash_core"] = stex("t_slash_core", core_atlas)
textures["t_slash_spark"] = stex("t_slash_spark", core_atlas)

# 3. t_slash_kiseki (512x1024 2-band split-V calligraphy ribbon + soft Bloom halo)
a2_0 = loader.load_rgba("effect/texture/170/kiseki_01_tu_0000.texture")
a2_2 = loader.load_rgba("effect/texture/170/kiseki_01_tu_0002.texture", size=(a2_0.shape[1], a2_0.shape[0]))
a2 = 0.68 * a2_0 + 0.32 * a2_2
lum2 = relink_color_correction(srgb_to_lin(a2[:, :, :3]), 1.0)[:, :, 0]
al2 = np.clip(a2[:, :, 3] * 1.52, 0.0, 1.0)
val2_raw = np.clip((lum2 ** 0.50) * al2 * 1.24, 0.0, 1.0)
val2_blur = blur_arr(val2_raw, 3.0)
fine_hi = np.clip((val2_raw - val2_blur * 0.85) * 2.8, 0.0, 1.0)
ridge2 = np.clip((np.clip((val2_raw - 0.42) / 0.48, 0.0, 1.0) ** 1.25) + fine_hi * 0.72, 0.0, 1.0)
val2_a = np.clip(val2_raw * 0.88 + ridge2 * 0.30, 0.0, 1.0)
kiseki_top_full = np.stack([
    np.clip((0.55 + 0.44 * ridge2) * val2_a, 0, 1),
    np.clip((0.30 + 0.56 * ridge2) * val2_a, 0, 1),
    np.clip((0.89 + 0.11 * ridge2) * val2_a, 0, 1),
    val2_a,
], axis=-1)
kiseki_top = np.asarray(Image.fromarray(np.clip(np.round(kiseki_top_full * 255), 0, 255).astype(np.uint8)).resize((1024, 248), Image.Resampling.LANCZOS), dtype=np.float32) / 255.0
ky_b, kx_b = np.mgrid[:248, :1024]
ku_b, kv_b = (kx_b + 0.5) / 1024.0, (ky_b + 0.5) / 248.0
k_blur = blur_arr(val2_raw, 28.0)
k_blur_res = np.asarray(Image.fromarray(np.clip(np.round(k_blur * 255), 0, 255).astype(np.uint8)).resize((1024, 248), Image.Resampling.LANCZOS), dtype=np.float32) / 255.0
k_edge = (np.sin(np.pi * kv_b) ** 0.55) * (np.sin(np.pi * ku_b) ** 0.42) * np.clip(np.minimum(kv_b, 1.0 - kv_b) / 0.08, 0, 1) * np.clip(np.minimum(ku_b, 1.0 - ku_b) / 0.05, 0, 1)
k_env = np.clip((0.52 + 0.48 * k_blur_res) * k_edge, 0.0, 1.0)
kiseki_bot = np.stack([
    np.clip(0.142 * k_env, 0, 1),
    np.clip(0.025 * k_env, 0, 1),
    np.clip(0.475 * k_env, 0, 1),
    np.clip(0.40 * k_env, 0, 1),
], axis=-1)
kiseki_atlas = np.zeros((512, 1024, 4), dtype=np.float32)
kiseki_atlas[0:248, :, :] = kiseki_top
kiseki_atlas[264:512, :, :] = kiseki_bot
textures["t_slash_kiseki"] = stex("t_slash_kiseki", kiseki_atlas)

# 4. t_slash_flash
m_k0 = loader.load_rgba("effect/texture/168/kiseki_00_tu_0000.texture")
fh, fw = m_k0.shape[:2]
fyy, fxx = np.mgrid[:fh, :fw]
fu, fv = (fxx + 0.5) / fw, (fyy + 0.5) / fh
a_shape = loader.load_rgba("effect/texture/016/010_tu_shape_uv.texture")
a_s = sample_wrap_bilinear(a_shape, fu, fv * 0.20, wrap_s=0, wrap_t=0)
lum_s = relink_color_correction(srgb_to_lin(a_s[:, :, :3]), 1.0)[:, :, 0]
fl = np.clip((0.20 + 0.80 * (lum_s ** 0.90)) * 1.25, 0, 1) * np.clip((m_k0[:, :, 3] ** 0.70) * 1.45, 0, 1)
fl_top_full = np.stack([np.clip(fl * 1.00, 0, 1), np.clip(fl * 0.79, 0, 1), np.clip(fl * 0.94, 0, 1), fl], axis=-1)
fl_top = np.asarray(Image.fromarray(np.clip(np.round(fl_top_full * 255), 0, 255).astype(np.uint8)).resize((1024, 248), Image.Resampling.LANCZOS), dtype=np.float32) / 255.0
fl_blur = blur_arr(fl, 22.0)
fl_blur_res = np.asarray(Image.fromarray(np.clip(np.round(fl_blur * 255), 0, 255).astype(np.uint8)).resize((1024, 248), Image.Resampling.LANCZOS), dtype=np.float32) / 255.0
fl_env = np.clip((0.40 + 0.60 * fl_blur_res) * k_edge, 0.0, 1.0)
fl_bot = np.stack([np.clip(0.095 * fl_env, 0, 1), np.clip(0.028 * fl_env, 0, 1), np.clip(0.205 * fl_env, 0, 1), np.clip(0.24 * fl_env, 0, 1)], axis=-1)
flash_atlas = np.zeros((512, 1024, 4), dtype=np.float32)
flash_atlas[0:248, :, :] = fl_top
flash_atlas[264:512, :, :] = fl_bot
textures["t_slash_flash"] = stex("t_slash_flash", flash_atlas)

# 5. t_aura_ribbon (1022 L05 & 5660 L19)
a_raw = loader.load_rgba("effect/texture/021/018_tu_aura.texture")
mb_burn = loader.load_rgba("effect/texture/002/007_ssk_ground-burn.texture", size=(512, 512))
a_aur = sample_wrap_bilinear(a_raw, u512, v512 * 0.50, wrap_s=0, wrap_t=0)
cc_aur = relink_color_correction(srgb_to_lin(a_aur[:, :, :3]), 0.40)
l05_a = np.clip((a_aur[:, :, 3] * mb_burn[:, :, 3] * 1.65) ** 1.12, 0.0, 1.0)
hi_l05 = np.clip((l05_a - 0.48) / 0.45, 0.0, 1.0)
rgb_l05 = np.stack([
    (0.54 + 0.24 * np.clip(cc_aur[:, :, 0] * 1.2 + hi_l05 * 0.35, 0, 1)) * l05_a,
    (0.22 + 0.26 * np.clip(cc_aur[:, :, 1] * 1.0 + hi_l05 * 0.35, 0, 1)) * l05_a,
    (0.95 + 0.05 * np.clip(cc_aur[:, :, 2] * 1.2 + hi_l05 * 0.25, 0, 1)) * l05_a,
], axis=-1)
textures["t_aura_ribbon"] = stex("t_aura_ribbon", np.concatenate([np.clip(rgb_l05, 0, 1), l05_a[:, :, None]], axis=-1))

# 6 & 8. t_aura_fire (L14) & t_niji_ring (L13)
niji_raw = loader.load_rgba("effect/texture/021/014_tu_niji2.texture")
ring_raw = loader.load_rgba("effect/texture/007/001_kd_ring03_mipmap.texture")
niji_s = sample_wrap_bilinear(niji_raw, u512 * 0.40, v512)
niji_cc = relink_color_correction(srgb_to_lin(niji_s[:, :, :3]), 0.50)
l14_a = np.clip(niji_s[:, :, 3], 0.0, 1.0)
textures["t_aura_fire"] = stex("t_aura_fire", np.stack([
    np.clip((0.86 + 0.14 * niji_cc[:, :, 0]) * l14_a, 0, 1),
    np.clip((0.16 + 0.14 * niji_cc[:, :, 1]) * l14_a, 0, 1),
    np.clip((0.78 + 0.22 * niji_cc[:, :, 2]) * l14_a, 0, 1),
    l14_a,
], axis=-1))

ring_s = sample_wrap_bilinear(ring_raw, u512 - 0.05, v512)
l13_mask = np.clip(niji_s[:, :, 3] * ring_s[:, :, 3] * 2.15, 0.0, 1.0)
raw_rb = (niji_cc[:, :, 0] * 3.0) / np.maximum(niji_cc[:, :, 2] * 4.5, 1e-4)
pink_w = np.clip((raw_rb - 0.26) / 0.42, 0.0, 1.0) ** 0.80
k_brush = loader.load_rgba("effect/texture/170/kiseki_01_tu_0002.texture", size=(512, 512))
k_lum = relink_color_correction(srgb_to_lin(k_brush[:, :, :3]), 1.0)[:, :, 0]
brush_mod = 0.80 + 0.32 * np.clip(k_lum ** 0.75, 0.0, 1.0)
textures["t_niji_ring"] = stex("t_niji_ring", np.stack([
    np.clip((0.55 + 0.45 * pink_w) * brush_mod * l13_mask, 0, 1),
    np.clip((0.28 + 0.20 * pink_w) * brush_mod * l13_mask, 0, 1),
    np.clip((1.00 - 0.28 * pink_w) * (0.90 + 0.14 * np.clip(k_lum ** 0.7, 0, 1)) * l13_mask, 0, 1),
    l13_mask,
], axis=-1))

# 7. t_sonic_ring (1022 L12 / 5660 L25)
c12_raw = loader.load_rgba("effect/texture/006/037_tko_sonic_02.texture")
m12_raw = loader.load_rgba("effect/texture/020/006_ya_portal.texture")
u12c, v12c = relink_texture_uv(u512, v512, 0.10, 0.32, 0.02, 0.20, 250.0)
u12m, v12m = relink_texture_uv(u512, v512, 0.50, 0.50, -0.04, 0.10, 0.0)
sc12 = sample_wrap_bilinear(c12_raw, u12c, v12c, wrap_s=1, wrap_t=1)
sm12 = sample_wrap_bilinear(m12_raw, u12m, v12m, wrap_s=0, wrap_t=0)
l12_a = np.clip((sc12[:, :, 3] * sm12[:, :, 3] * 5.0 - 0.015) * 6.2, 0.0, 1.0)
textures["t_sonic_ring"] = stex("t_sonic_ring", np.stack([np.clip(0.88 * l12_a, 0, 1), np.clip(0.24 * l12_a, 0, 1), np.clip(1.00 * l12_a, 0, 1), l12_a], axis=-1))

# 9, 10, 11. Noise & Flow Normal
a_n = loader.load_rgba("effect/texture/020/004_sp_noize02.texture")
n_sm = blur_arr(np.clip(a_n[:, :, 0] * a_n[:, :, 3], 0, 1), 12.0)
n_val = 0.14 + 0.86 * ((n_sm - float(n_sm.min())) / max(1e-5, float(n_sm.max() - n_sm.min())))
textures["t_noise_erosion"] = stex("t_noise_erosion", np.stack([n_val, n_val, n_val, np.ones_like(n_val)], axis=-1))

a_b = loader.load_rgba("effect/texture/002/007_ssk_ground-burn.texture")
b_sm = blur_arr(np.clip((a_b[:, :, 0] * 0.7 + a_b[:, :, 3] * 0.3) * a_b[:, :, 3], 0, 1), 6.0)
b_val = 0.14 + 0.86 * ((b_sm - float(b_sm.min())) / max(1e-5, float(b_sm.max() - b_sm.min())))
textures["t_noise_burn"] = stex("t_noise_burn", np.stack([b_val, b_val, b_val, np.ones_like(b_val)], axis=-1))

textures["t_flow_normal"] = stex("t_flow_normal", loader.load_rgba("effect/texture/004/002_kd_nmsmoke02_l_n.texture"), is_normal=True)

# --- 1B. Shared accents & ground (8) ---

# 12. t_butterfly (hollow blue-violet filigree, ZERO black square!)
half_bf = loader.load_rgba("effect/texture/100/000_tu_butterfly_naru_bc1.texture")
full_bf = np.concatenate([half_bf, half_bf[:, ::-1, :]], axis=1)
full_bf = np.roll(full_bf, 4, axis=0)
full_bf[:4, :, :] = 0.0
b_lum = 0.30 * full_bf[:, :, 0] + 0.59 * full_bf[:, :, 1] + 0.11 * full_bf[:, :, 2]
b_max = np.max(full_bf[:, :, :3], axis=-1)
b_alpha = np.clip((b_max - 0.075) / 0.24, 0.0, 1.0) ** 0.72
b_hi = np.clip((b_lum - 0.35) / 0.55, 0.0, 1.0)
b_rgb = np.stack([
    np.clip((0.54 + 0.34 * b_hi) * (b_alpha > 0.01), 0, 1),
    np.clip((0.38 + 0.38 * b_hi) * (b_alpha > 0.01), 0, 1),
    np.clip((0.98 + 0.02 * b_hi) * (b_alpha > 0.01), 0, 1),
], axis=-1)
textures["t_butterfly"] = stex("t_butterfly", np.concatenate([b_rgb, (b_alpha * 0.94)[:, :, None]], axis=-1))

# 13. t_star_light (rotated +45° '+' cross star)
im_star_rot = loader.load_pil("effect/texture/000/008_sp_new_light03.texture").rotate(45.0, resample=Image.Resampling.BICUBIC, expand=False)
S_ST = 256
inner_sz = int(round(S_ST * 0.74))
canvas_st = Image.new("RGBA", (S_ST, S_ST), (0, 0, 0, 0))
canvas_st.paste(im_star_rot.resize((inner_sz, inner_sz), Image.Resampling.LANCZOS), ((S_ST - inner_sz) // 2, (S_ST - inner_sz) // 2))
a_st = np.asarray(canvas_st, dtype=np.float32) / 255.0
st_lum = np.max(a_st[:, :, :3], axis=-1)
st_cross = np.clip((a_st[:, :, 3] * st_lum) ** 0.85 * 1.65, 0.0, 1.0)
st_core = np.clip((st_lum - 0.42) / 0.50, 0.0, 1.0) ** 1.15
syy, sxx = np.mgrid[:S_ST, :S_ST]
sr = np.sqrt(((sxx + 0.5) / S_ST * 2.0 - 1.0) ** 2 + ((syy + 0.5) / S_ST * 2.0 - 1.0) ** 2)
st_halo = np.clip(0.115 * np.exp(-(sr * sr) / (2.0 * 0.175 * 0.175)) * (np.clip((0.92 - sr) / 0.28, 0.0, 1.0) ** 1.4), 0.0, 1.0)
st_a = np.clip(np.maximum(st_cross, st_halo), 0.0, 1.0)
st_rgb = np.stack([np.clip(0.76 + 0.14 * st_cross + 0.10 * st_core, 0, 1), np.clip(0.56 + 0.22 * st_cross + 0.22 * st_core, 0, 1), np.clip(0.98 + 0.02 * st_core, 0, 1)], axis=-1)
textures["t_star_light"] = stex("t_star_light", np.concatenate([st_rgb, st_a[:, :, None]], axis=-1))

# 14. t_sakura_petal (000_tu_034_bara_bc1 vivid magenta-violet rose/sakura petal for Setsuna!)
pet_raw = loader.load_rgba("effect/texture/024/000_tu_034_bara_bc1.texture", size=256)
p_max = np.max(pet_raw[:, :, :3], axis=-1)
p_a = np.clip((p_max - 0.08) / 0.32, 0.0, 1.0) ** 0.78 * np.clip(pet_raw[:, :, 3] * 1.4, 0, 1)
p_hi = np.clip((p_max - 0.45) / 0.50, 0.0, 1.0)
p_rgb = np.stack([
    np.clip((0.88 + 0.12 * p_hi) * (p_a > 0.01), 0, 1),
    np.clip((0.28 + 0.42 * p_hi) * (p_a > 0.01), 0, 1),
    np.clip((0.98 + 0.02 * p_hi) * (p_a > 0.01), 0, 1),
], axis=-1)
textures["t_sakura_petal"] = stex("t_sakura_petal", np.concatenate([p_rgb, (p_a * 0.96)[:, :, None]], axis=-1))

# 15, 16, 17, 18, 19. Water ripple, splash, dust, orb glow, distort mask
hm = loader.load_rgba("effect/texture/003/008_ssk_hamon.texture")
shib = loader.load_rgba("effect/texture/003/005_tk_shibuki3.texture", size=(hm.shape[1], hm.shape[0]))
# Expanding ground shockwave ring (Relink 5600/5620/5640 L12 008_uti_ring + 5660 L37 + L03 water ripple): bright outer ring fading smoothly to 0 at edge!
wh_h, wh_w = hm.shape[0], hm.shape[1]
wyy, wxx = np.mgrid[:wh_h, :wh_w]
wr_rad = np.sqrt(((wxx + 0.5) / wh_w * 2.0 - 1.0) ** 2 + ((wyy + 0.5) / wh_h * 2.0 - 1.0) ** 2)
ring_band = np.exp(-((wr_rad - 0.70) / 0.22) ** 2) * np.clip((0.98 - wr_rad) / 0.14, 0.0, 1.0)
inner_fill = 0.30 * np.exp(-(wr_rad / 0.62) ** 2) * np.clip((0.96 - wr_rad) / 0.18, 0.0, 1.0)
hm_mod = 0.55 + 0.65 * np.clip(hm[:, :, 3] * (0.55 + 0.45 * shib[:, :, 3]) * 1.4, 0.0, 1.0)
wr = np.clip((ring_band * 0.92 + inner_fill) * hm_mod, 0.0, 1.0)
wr_hi = np.clip((wr - 0.48) / 0.45, 0.0, 1.0)
textures["t_water_ripple"] = stex("t_water_ripple", np.stack([
    np.clip((0.64 + 0.34 * wr_hi) * wr, 0, 1),
    np.clip((0.32 + 0.48 * wr_hi) * wr, 0, 1),
    np.clip((0.97 + 0.03 * wr_hi) * wr, 0, 1),
    wr,
], axis=-1))

wm = loader.load_rgba("effect/texture/003/006_tko_water_0007_01.texture")
shib2 = loader.load_rgba("effect/texture/003/005_tk_shibuki3.texture", size=(wm.shape[1], wm.shape[0]))
ws_a = np.clip(shib2[:, :, 3] * wm[:, :, 3] * 1.35, 0, 1) * radial_mask(wm.shape[1], wm.shape[0])
ws_rgb = np.stack([np.clip(shib2[:, :, 0] * 0.85 + 0.15, 0, 1), np.clip(shib2[:, :, 1] * 0.82 + 0.12, 0, 1), np.clip(shib2[:, :, 2] * 0.95 + 0.15, 0, 1)], axis=-1)
textures["t_water_splash"] = stex("t_water_splash", np.concatenate([ws_rgb, ws_a[:, :, None]], axis=-1))

a_dst = loader.load_rgba("effect/texture/003/004_dust00_sp.texture")
d_a = np.clip(a_dst[:, :, 3] * 0.85, 0, 1) * radial_mask(a_dst.shape[1], a_dst.shape[0])
textures["t_dust"] = stex("t_dust", np.concatenate([a_dst[:, :, :3], d_a[:, :, None]], axis=-1))

a_orb = loader.load_rgba("effect/texture/000/003_uti_light02.texture")
o_a = np.clip(a_orb[:, :, 3] * 1.10, 0, 1)
textures["t_orb_glow"] = stex("t_orb_glow", np.concatenate([np.ones_like(a_orb[:, :, :3]), o_a[:, :, None]], axis=-1))

a_hos = loader.load_rgba("effect/texture/000/000_uti_hosei13.texture", 256)
dm = np.clip(a_hos[:, :, 3] * radial_mask(256), 0, 1)
textures["t_distort_mask"] = stex("t_distort_mask", np.stack([dm, dm, dm, dm], axis=-1))

# --- 1C. Xian Muzzle & Flying Shot 1000 Textures (5) — EXACT Relink UV/clamp/luminance formulas! ---

# 20. t_shot_dark (512x512 2-band split-V atlas: TOP=1000 L04 JET-BLACK serrated ink bom*smk, BOT=1000 L08 sharp fiery violet flame tongues lava*smk)
bom_raw = loader.load_rgba("effect/texture/021/001_ya_uv_bom.texture")
smk_raw = loader.load_rgba("effect/texture/210/003_smoke_06.texture")
lava_raw = loader.load_rgba("effect/texture/021/019_tu_lava.texture")
gy_s, gx_s = np.mgrid[:248, :512]
u_s, v_s = (gx_s + 0.5) / 512.0, (gy_s + 0.5) / 248.0

# TOP band: L04 001_ya_uv_bom * 003_smoke_06 — Relink rgba=[0.03,0.01,0.07,2.0] JET-BLACK jagged ink shell (ZERO fog floor!)
u4c, v4c = relink_texture_uv(u_s, v_s, 1.0, 1.0, -0.3, 0.0, 90.0)
u4m, v4m = relink_texture_uv(u_s, v_s, 4.0, 1.0, 0.0, 0.2, 180.0)
bom_s = sample_wrap_bilinear(bom_raw, u4c, v4c, wrap_s=1, wrap_t=0)
smk4_s = sample_wrap_bilinear(smk_raw, u4m, v4m, wrap_s=0, wrap_t=1)
bom_cut = np.clip((bom_s[:, :, 0] - 0.06) / 0.34, 0.0, 1.0) ** 1.02
smk4_cut = np.clip((smk4_s[:, :, 3] - 0.16) / 0.58, 0.0, 1.0) ** 1.18
sd4_a = np.clip(bom_cut * (0.14 + 0.86 * smk4_cut) * 2.15, 0.0, 1.0)
sd4_a *= np.clip((v_s - 0.12) / 0.18, 0.0, 1.0)
# Deep ink-black interior with dark-indigo rim so L04 darkens background cleanly under shot_dark's bright violet colA_lin!
band_l04 = np.stack([
    np.clip((0.045 + 0.035 * bom_cut) * sd4_a, 0, 1),
    np.clip((0.014 + 0.014 * bom_cut) * sd4_a, 0, 1),
    np.clip((0.095 + 0.065 * bom_cut) * sd4_a, 0, 1),
    sd4_a,
], axis=-1)

# BOT band: L08 019_tu_lava * 003_smoke_06 — Relink rgba=[1.0,0.25,2.0,1.0] crisp torn flame tendrils + fine high-freq streaks!
u8c, v8c = relink_texture_uv(u_s, v_s, 0.5, 4.0, -0.3, 0.0, 90.0)
u8m, v8m = relink_texture_uv(u_s, v_s, 4.0, 1.0, 0.0, 0.0, 180.0)
lava_s = sample_wrap_bilinear(lava_raw, u8c, v8c, wrap_s=0, wrap_t=0)
smk8_s = sample_wrap_bilinear(smk_raw, u8m, v8m, wrap_s=0, wrap_t=1)
lava_fine = sample_wrap_bilinear(lava_raw, u8c * 2.2, v8c * 2.2, wrap_s=0, wrap_t=0)[:, :, 0]
lava_cut = np.clip((lava_s[:, :, 0] - 0.16) / 0.52, 0.0, 1.0) ** 1.15
smk8_cut = np.clip((smk8_s[:, :, 3] - 0.22) / 0.54, 0.0, 1.0) ** 1.25
sd8_a = np.clip(lava_cut * (0.10 + 0.90 * smk8_cut) * (0.62 + 0.72 * np.clip(lava_fine / 0.55, 0, 1)) * 2.35, 0.0, 1.0)
sd8_a *= np.clip((v_s - 0.05) / 0.18, 0.0, 1.0) ** 1.10
sd8_hi = np.clip((sd8_a - 0.44) / 0.50, 0.0, 1.0) ** 1.35
# Deep dark-indigo outer flame skirt transitioning sharply to vivid luminous magenta-lavender inner flame spines (boosts oblique tail std!)
band_l08 = np.stack([
    np.clip((0.06 + 0.94 * sd8_hi) * sd8_a, 0, 1),
    np.clip((0.02 + 0.72 * sd8_hi) * sd8_a, 0, 1),
    np.clip((0.18 + 0.82 * sd8_hi) * sd8_a, 0, 1),
    sd8_a,
], axis=-1)

shot_dark_atlas = np.zeros((512, 512, 4), dtype=np.float32)
shot_dark_atlas[0:248, :, :] = band_l04
shot_dark_atlas[264:512, :, :] = band_l08
textures["t_shot_dark"] = stex("t_shot_dark", shot_dark_atlas)

# 21. t_shot_core (1000 L05: 025_tk_nobi01 sculpted with crisp fiery lava ridges -> razor serrated electric-violet crescent edge!)
nobi_raw = loader.load_rgba("effect/texture/006/025_tk_nobi01.texture")
u5c, v5c = relink_texture_uv(u512, v512, 1.0, 1.0, -0.3, 0.0, 90.0)
nobi_s = sample_wrap_bilinear(nobi_raw, u5c, v5c, wrap_s=1, wrap_t=0)
u5l, v5l = relink_texture_uv(u512, v512, 0.6, 4.5, -0.3, 0.0, 90.0)
lava5_s = sample_wrap_bilinear(lava_raw, u5l, v5l, wrap_s=0, wrap_t=0)
lava5_ridge = np.clip((lava5_s[:, :, 0] - 0.14) / 0.52, 0.0, 1.0) ** 0.90
nobi_edge = np.clip((nobi_s[:, :, 3] - 0.08) / 0.78, 0.0, 1.0) ** 0.85
sc_a = np.clip(nobi_edge * (0.42 + 0.78 * lava5_ridge) * 1.48, 0.0, 1.0) * np.clip((v512 - 0.24) / 0.20, 0.0, 1.0)
sc_hi = np.clip((sc_a - 0.44) / 0.48, 0.0, 1.0) ** 1.15
textures["t_shot_core"] = stex("t_shot_core", np.stack([
    np.clip((0.68 + 0.32 * sc_hi) * sc_a, 0, 1),
    np.clip((0.28 + 0.60 * sc_hi) * sc_a, 0, 1),
    np.clip((0.97 + 0.03 * sc_hi) * sc_a, 0, 1),
    sc_a,
], axis=-1))

# 22. t_shot_ribs (1000 L03 & 5472/5473 L13 ef007e: RAZOR-SHARP SERRATED JET-BLACK/DARK-VIOLET INK SPIKES!)
u_r180, v_r180 = relink_texture_uv(u512, v512, 1.0, 1.0, 0.0, 0.0, 180.0)
u_nz42, v_nz42 = relink_texture_uv(u512, v512, 4.0, 2.0, 0.0, 0.0, 180.0)
cs_s = sample_wrap_bilinear(a00_raw, u_r180, v_r180, 0, 0)
nz_s = sample_wrap_bilinear(a_n, u_nz42, v_nz42, 0, 0)
cs_sharp = np.clip((cs_s[:, :, 3] - 0.08) / 0.60, 0.0, 1.0) ** 0.85
nz_jag = np.clip((nz_s[:, :, 3] - 0.20) / 0.52, 0.0, 1.0) ** 1.05
rib_a = np.clip(cs_sharp * (0.28 + 0.72 * nz_jag) * 2.25, 0.0, 1.0)
rib_hi = np.clip((cs_s[:, :, 0] - 0.30) / 0.58, 0.0, 1.0) ** 1.4
textures["t_shot_ribs"] = stex("t_shot_ribs", np.stack([
    np.clip((0.18 + 0.24 * rib_hi) * rib_a, 0, 1),
    np.clip((0.06 + 0.12 * rib_hi) * rib_a, 0, 1),
    np.clip((0.30 + 0.32 * rib_hi) * rib_a, 0, 1),
    rib_a,
], axis=-1))

# 23. t_shot_wind (1000 L06 & 5472/5473 L14/L15 ef0046/ef0040: crisp sharp white-lavender shockwave wind streaks!)
w4_raw = loader.load_rgba("effect/texture/550/004_wind_004.texture")
u_w4, v_w4 = relink_texture_uv(u512, v512, 4.0, 1.0, 0.0, -0.5, 180.0)
w4_s = sample_wrap_bilinear(w4_raw, u_w4, v_w4, 0, 0)
w4_a = np.clip(((w4_s[:, :, 3] - 0.12) / 0.62), 0.0, 1.0) ** 1.20
w4_a = np.clip(w4_a * 1.42, 0.0, 1.0)
w4_hi = np.clip((w4_a - 0.38) / 0.50, 0.0, 1.0)
textures["t_shot_wind"] = stex("t_shot_wind", np.stack([
    np.clip((0.70 + 0.28 * w4_hi) * w4_a, 0, 1),
    np.clip((0.40 + 0.48 * w4_hi) * w4_a, 0, 1),
    np.clip((0.98 + 0.02 * w4_hi) * w4_a, 0, 1),
    w4_a,
], axis=-1))

# 24. t_muzzle_streak (5472/5473 L01/L02/L16 & 5660 L04/L05: 022_firetail_wind * 008_kd_grad02 [r=90°])
fw_raw = loader.load_rgba("effect/texture/006/022_firetail_wind_lp_tu_0000.texture", size=256)
gd_raw = loader.load_rgba("effect/texture/006/008_kd_grad02_mipmap.texture")
yy256, xx256 = np.mgrid[:256, :256]
u256, v256 = (xx256 + 0.5) / 256.0, (yy256 + 0.5) / 256.0
ug90, vg90 = relink_texture_uv(u256, v256, 1.0, 1.0, 0.0, 0.0, 90.0)
gd_s = sample_wrap_bilinear(gd_raw, ug90, vg90, 1, 1)
fw_lum = relink_color_correction(srgb_to_lin(fw_raw[:, :, :3]), 1.0)[:, :, 0]
ms_a = np.clip((fw_lum ** 0.55) * fw_raw[:, :, 3] * np.clip(gd_s[:, :, 3] * 1.4, 0, 1) * 1.4, 0.0, 1.0)
ms_hi = np.clip((ms_a - 0.40) / 0.50, 0.0, 1.0)
textures["t_muzzle_streak"] = stex("t_muzzle_streak", np.stack([
    np.clip((0.64 + 0.36 * ms_hi) * ms_a, 0, 1),
    np.clip((0.32 + 0.56 * ms_hi) * ms_a, 0, 1),
    np.clip((0.96 + 0.04 * ms_hi) * ms_a, 0, 1),
    ms_a,
], axis=-1))

# --- 1D. Setsuna Charge / Giant Slash / Burst Textures (10) — EXACT Relink UV/channel formulas! ---

# 25. t_charge_swirl (5600/5620/5640 L05 065.epb: crisp swirling tendrils with wide transparent ground gaps!)
ya_aur = loader.load_rgba("effect/texture/020/002_ya_aura_uv_01.texture")
zanz_raw = loader.load_rgba("effect/texture/006/023_tk_004_zanzou.texture")
u_sw_c, v_sw_c = relink_texture_uv(u512, v512, 2.0, 1.0, 0.0, 0.0, 0.0)
u_sw_m, v_sw_m = relink_texture_uv(u512, v512, 2.0, 1.0, 0.0, 0.0, 180.0)
ya_sw = sample_wrap_bilinear(ya_aur, u_sw_c, v_sw_c, 0, 0)
zanz_sw = sample_wrap_bilinear(zanz_raw, u_sw_m, v_sw_m, 0, 1)
sw_a = np.clip((np.clip((ya_sw[:, :, 3] - 0.18) / 0.72, 0.0, 1.0) ** 1.15) * (0.14 + 0.86 * np.clip((zanz_sw[:, :, 3] - 0.12) / 0.45, 0, 1)) * 1.65, 0.0, 1.0)
sw_hi = np.clip((sw_a - 0.42) / 0.46, 0.0, 1.0)
textures["t_charge_swirl"] = stex("t_charge_swirl", np.stack([
    np.clip((0.68 + 0.30 * sw_hi) * sw_a, 0, 1),
    np.clip((0.36 + 0.52 * sw_hi) * sw_a, 0, 1),
    np.clip((0.97 + 0.03 * sw_hi) * sw_a, 0, 1),
    sw_a,
], axis=-1))

# 26. t_charge_vortex (S2: 5600/5620/5640 L09..L11 ef002f — blend="alpha" jagged dark-ink interior + blazing white-lavender crystal shard rims!)
gt_raw = loader.load_rgba("effect/texture/021/000_gtail00.texture")
port_raw = loader.load_rgba("effect/texture/020/006_ya_portal.texture")
u_gt, v_gt = relink_texture_uv(u512, v512, 2.0, 1.0, 0.0, 0.0, 0.0)
u_pt, v_pt = relink_texture_uv(u512, v512, 3.0, 0.25, 0.0, 0.15, 0.0)
gt_s = sample_wrap_bilinear(gt_raw, u_gt, v_gt, 0, 0)
pt_s = sample_wrap_bilinear(port_raw, u_pt, v_pt, 0, 0)
gt_lum = np.clip((gt_s[:, :, 0] - 0.30) / 0.54, 0.0, 1.0) ** 1.18
pt_cut = np.clip((pt_s[:, :, 3] - 0.16) / 0.50, 0.0, 1.0) ** 1.05
vx_a = np.clip(gt_lum * (0.14 + 0.86 * pt_cut) * 1.95, 0.0, 1.0)
# High-pass crystal rim edge on top of deep dark-indigo ink body!
vx_blur = blur_arr(vx_a, 3.2)
vx_rim = np.clip((vx_a - vx_blur * 0.72) * 3.8 + np.clip((vx_a - 0.68) / 0.30, 0.0, 1.0) * 0.85, 0.0, 1.0)
textures["t_charge_vortex"] = stex("t_charge_vortex", np.stack([
    np.clip((0.10 + 0.88 * vx_rim) * vx_a, 0, 1),
    np.clip((0.03 + 0.76 * vx_rim) * vx_a, 0, 1),
    np.clip((0.24 + 0.76 * vx_rim) * vx_a, 0, 1),
    vx_a,
], axis=-1))

# 27. t_charge_funnel (5600/5620/5640 L08 & 5660 L31 ef0006: crisp violet energy cone ribs)
hos512 = loader.load_rgba("effect/texture/000/000_uti_hosei13.texture", size=512)
u_b90, v_b90 = relink_texture_uv(u512, v512, 1.0, 1.0, 0.0, 0.0, 90.0)
sh90 = sample_wrap_bilinear(a_shape, u_b90, v_b90, 0, 0)
fn_a = np.clip((np.clip((hos512[:, :, 3] - 0.12) / 0.78, 0.0, 1.0) * (0.15 + 0.85 * np.clip((sh90[:, :, 3] - 0.15) / 0.75, 0.0, 1.0))) ** 1.05 * 1.45, 0.0, 1.0)
fn_hi = np.clip((fn_a - 0.42) / 0.46, 0.0, 1.0)
textures["t_charge_funnel"] = stex("t_charge_funnel", np.stack([
    np.clip((0.62 + 0.36 * fn_hi) * fn_a, 0, 1),
    np.clip((0.32 + 0.52 * fn_hi) * fn_a, 0, 1),
    np.clip((0.97 + 0.03 * fn_hi) * fn_a, 0, 1),
    fn_a,
], axis=-1))

# 28. t_charge_lightning (S2: 5600 L15 / 5620 L16 / 5640 L17 037.epb — blend="alpha" razor jagged crystal shards with dark-plum core + bright lavender rim!)
ya_aur512 = loader.load_rgba("effect/texture/020/002_ya_aura_uv_01.texture", size=512)
thnd = loader.load_rgba("effect/texture/020/008_ya_uv_thnd_01.texture", size=512)
lt_raw = np.clip((thnd[:, :, 3] - 0.08) / 0.52, 0.0, 1.0) * (0.35 + 0.65 * np.clip((ya_aur512[:, :, 3] - 0.10) / 0.68, 0.0, 1.0))
lt_a = np.clip((lt_raw * 2.15) ** 0.82, 0.0, 1.0)
lt_blur = blur_arr(lt_a, 3.0)
lt_rim = np.clip((lt_a - lt_blur * 0.68) * 3.6 + np.clip((lt_a - 0.62) / 0.34, 0.0, 1.0) * 0.90, 0.0, 1.0)
textures["t_charge_lightning"] = stex("t_charge_lightning", np.stack([
    np.clip((0.14 + 0.85 * lt_rim) * lt_a, 0, 1),
    np.clip((0.05 + 0.78 * lt_rim) * lt_a, 0, 1),
    np.clip((0.30 + 0.70 * lt_rim) * lt_a, 0, 1),
    lt_a,
], axis=-1))

# 29. t_charge_dome (5600 L19 / 5620 L22 / 5640 L23 / 5660 L40 035.epb: crisp sharp wisps with airy ground gaps!)
a03i = loader.load_rgba("effect/texture/192/000_aura_03_i.texture", size=512)
zanz_s = sample_wrap_bilinear(zanz_raw, u_r180, v_r180, 0, 1)
dm_a = np.clip((np.clip((a03i[:, :, 0] * a03i[:, :, 3] - 0.08) / 0.66, 0.0, 1.0) ** 0.95) * (0.18 + 0.82 * np.clip((zanz_s[:, :, 3] - 0.14) / 0.45, 0, 1)) * 1.90, 0.0, 1.0)
dm_hi = np.clip((dm_a - 0.40) / 0.48, 0.0, 1.0)
textures["t_charge_dome"] = stex("t_charge_dome", np.stack([
    np.clip((0.68 + 0.30 * dm_hi) * dm_a, 0, 1),
    np.clip((0.36 + 0.50 * dm_hi) * dm_a, 0, 1),
    np.clip((0.97 + 0.03 * dm_hi) * dm_a, 0, 1),
    dm_a,
], axis=-1))

# 30. t_charge_pillar (S1: 5620 L17-18 / 5640 L18-19 tall razor-sharp vertical cyan-lavender & violet light beams from 002_ya_aura_uv_01 + 022_fire * 001_sp_smoke02!)
fire22 = loader.load_rgba("effect/texture/021/022_fire.texture", size=512)
smk02_512 = loader.load_rgba("effect/texture/001/001_sp_smoke02.texture", size=512)
pil_core = np.exp(-((u512 - 0.50) / 0.065) ** 2)
pil_body = np.exp(-((u512 - 0.50) / 0.21) ** 2)
pil_sub = np.exp(-((u512 - 0.28) / 0.045) ** 2) * 0.55 + np.exp(-((u512 - 0.74) / 0.045) ** 2) * 0.55
pil_v_env = np.clip(v512 / 0.07, 0.0, 1.0) * np.clip((1.0 - v512) / 0.18, 0.0, 1.0) ** 0.72
pil_tex = 0.55 + 0.45 * np.clip((ya_aur512[:, :, 3] * 0.6 + fire22[:, :, 3] * smk02_512[:, :, 3] * 0.8), 0.0, 1.0)
pil_a = np.clip((pil_body * 0.72 + pil_core * 0.95 + pil_sub) * pil_tex * pil_v_env * 1.35, 0.0, 1.0)
pil_hi = np.clip(pil_core * 0.95 + pil_sub * 0.75, 0.0, 1.0)
# Pale cyan-white bright needle core + electric lavender-violet edges matching Relink 5640 L18/L19!
textures["t_charge_pillar"] = stex("t_charge_pillar", np.stack([
    np.clip((0.46 + 0.48 * pil_hi) * pil_a, 0, 1),
    np.clip((0.36 + 0.58 * pil_hi) * pil_a, 0, 1),
    np.clip((0.98 + 0.02 * pil_hi) * pil_a, 0, 1),
    pil_a,
], axis=-1))

# 31. t_setsuna_dark_sweep (s99711: organic longitudinal calligraphy streak erosion mask for halo-free Setsuna 5660 L16/L17 ribbon!)
b512_sm = blur_arr(np.clip((mb_burn[:, :, 0] * 0.7 + mb_burn[:, :, 3] * 0.3) * mb_burn[:, :, 3], 0, 1), 3.6)
b512_n = (b512_sm - float(b512_sm.min())) / max(1e-5, float(b512_sm.max() - b512_sm.min()))
v_norm = np.clip(v512 / 0.48, 0.0, 1.0)
# Preserves full ribbon IoU through 2.13s while carving feathered outer/inner skirts at 2.03s & bold longitudinal calligraphy streaks at 2.13s!
streak_band = 0.50 + 0.32 * np.cos(2.0 * np.pi * (3.0 * v_norm + 0.16 * b512_n)) + 0.16 * np.sin(2.0 * np.pi * (6.0 * v_norm - 0.32 * u512))
edge_feather = np.clip(v_norm / 0.10, 0.0, 1.0) * np.clip((1.0 - v_norm) / 0.12, 0.0, 1.0)
u_tail_lift = 0.22 * np.clip((u512 - 0.30) / 0.70, 0.0, 1.0)
wipe_arc = np.clip((0.14 + 0.42 * streak_band + 0.28 * b512_n + u_tail_lift) * (0.58 + 0.42 * edge_feather), 0.0, 1.0)
textures["t_setsuna_dark_sweep"] = stex("t_setsuna_dark_sweep", np.stack([wipe_arc, wipe_arc, wipe_arc, np.ones_like(wipe_arc)], axis=-1))

# 32. t_setsuna_outer_ring (5660 L22 033.epb lingering 100f crackling electric-indigo outer ring: 2-band split-V atlas!)
# TOP: razor-crisp broken crackling 019_kd_strip07 * 001_sp_smoke02 * 004_sp_noize02 calligraphy flecks | BOT: sheer electric-blue glow band
str07_raw = loader.load_rgba("effect/texture/006/019_kd_strip07.texture")
smk02_raw = loader.load_rgba("effect/texture/001/001_sp_smoke02.texture")
u_or, v_or = relink_texture_uv(u_s, v_s, 1.0, 0.72, 0.0, 0.10, 0.0)
str07_s = sample_wrap_bilinear(str07_raw, u_or, v_or, 1, 1)
smk02_s = sample_wrap_bilinear(smk02_raw, u_s, v_s, 0, 0)
nz_or = sample_wrap_bilinear(a_n, u_s * 6.0, v_s * 3.0, 0, 0)
or_crackle = np.clip((nz_or[:, :, 3] - 0.24) / 0.46, 0.0, 1.0) ** 1.15
or_base = (np.clip((str07_s[:, :, 3] - 0.06) / 0.42, 0.0, 1.0) ** 0.72) * (0.30 + 0.70 * np.clip((smk02_s[:, :, 3] - 0.10) / 0.50, 0.0, 1.0))
or_top_a = np.clip(or_base * (0.38 + 1.10 * or_crackle) * 1.58, 0.0, 1.0)
or_top_hi = np.clip((or_top_a - 0.34) / 0.52, 0.0, 1.0)
or_top = np.stack([
    np.clip((0.32 + 0.56 * or_top_hi) * or_top_a, 0, 1),
    np.clip((0.18 + 0.62 * or_top_hi) * or_top_a, 0, 1),
    np.clip((0.99 + 0.01 * or_top_hi) * or_top_a, 0, 1),
    or_top_a,
], axis=-1)
or_env = (np.sin(np.pi * v_s) ** 0.60) * (np.sin(np.pi * u_s) ** 0.40) * np.clip(np.minimum(v_s, 1.0 - v_s) / 0.08, 0, 1)
or_bot_a = np.clip(0.42 * or_env * (0.62 + 0.38 * or_crackle), 0.0, 1.0)
or_bot = np.stack([
    np.clip(0.18 * or_bot_a, 0, 1),
    np.clip(0.09 * or_bot_a, 0, 1),
    np.clip(0.99 * or_bot_a, 0, 1),
    or_bot_a,
], axis=-1)
or_atlas = np.zeros((512, 512, 4), dtype=np.float32)
or_atlas[0:248, :, :] = or_top
or_atlas[264:512, :, :] = or_bot
textures["t_setsuna_outer_ring"] = stex("t_setsuna_outer_ring", or_atlas)

# 33. t_burst_cut (Bonus: 1992 L01 razor-jagged multi-strand horizontal dimensional lightning rip from 006_ya_portal * 020_fractal_circle_000!)
port512 = loader.load_rgba("effect/texture/020/006_ya_portal.texture", size=512)
frac_c = loader.load_rgba("effect/texture/000/020_fractal_circle_000.texture", size=512)
bc_env_u = (np.sin(np.pi * u512) ** 0.62) * np.clip(np.minimum(u512, 1.0 - u512) / 0.05, 0, 1)
# High-frequency fractal jagged horizontal displacement along v=0.50 (3 crisp bright forked dimensional lightning cracks!)
j_n1 = (port512[256, :, 3] - 0.5) * 0.11 + (frac_c[200, :, 3] - 0.5) * 0.09
j_n2 = (port512[128, :, 3] - 0.5) * 0.16 - (frac_c[320, :, 3] - 0.5) * 0.12
j_n3 = (port512[384, :, 3] - 0.5) * 0.18 + (frac_c[96, :, 3] - 0.5) * 0.14
bc_main = np.exp(-((v512 - (0.50 + j_n1[None, :])) / 0.044) ** 2) * bc_env_u
bc_fork1 = np.exp(-((v512 - (0.42 + j_n2[None, :])) / 0.026) ** 2) * bc_env_u * np.clip((port512[:, :, 3] - 0.15) / 0.48, 0, 1) * 0.95
bc_fork2 = np.exp(-((v512 - (0.58 + j_n3[None, :])) / 0.026) ** 2) * bc_env_u * np.clip((frac_c[:, :, 3] - 0.18) / 0.48, 0, 1) * 0.90
bc_jag_halo = np.clip((port512[:, :, 3] * frac_c[:, :, 3] - 0.04) / 0.42, 0.0, 1.0) * np.exp(-((v512 - 0.50) / 0.16) ** 2) * bc_env_u * 0.78
bc_a = np.clip(np.maximum.reduce([bc_main, bc_fork1, bc_fork2, bc_jag_halo]), 0.0, 1.0)
bc_core = np.clip(np.maximum(bc_main ** 0.80, np.maximum(bc_fork1, bc_fork2) * 0.80), 0.0, 1.0)
textures["t_burst_cut"] = stex("t_burst_cut", np.stack([
    np.clip((0.72 + 0.28 * bc_core) * bc_a, 0, 1),
    np.clip((0.36 + 0.64 * bc_core) * bc_a, 0, 1),
    np.clip((0.98 + 0.02 * bc_core) * bc_a, 0, 1),
    bc_a,
], axis=-1))

# 34. t_burst_flash (1992 L03 & 5600/5620/5640/5660 soft violet-pink radial core flash: 000_uti_hosei13)
bf_a = np.clip(a_hos[:, :, 3] * radial_mask(256) * 1.25, 0.0, 1.0)
bf_hi = np.clip((bf_a - 0.45) / 0.50, 0.0, 1.0)
textures["t_burst_flash"] = stex("t_burst_flash", np.stack([
    np.clip((0.70 + 0.28 * bf_hi), 0, 1),
    np.clip((0.36 + 0.56 * bf_hi), 0, 1),
    np.clip((0.98 + 0.02 * bf_hi), 0, 1),
    bf_a,
], axis=-1))

# --- 1E. Dedicated Detail Textures (5: s99715..s99719) ---

# 35. t_spark_flake (s99715: X2/S5 crisp fractured crystal ember from 000_sp_hosei02_04 * 004_sp_noize02 — razor 4-6 px crystal shard!)
hs04 = loader.load_rgba("effect/texture/001/000_sp_hosei02_04.texture", size=128)
nz128 = loader.load_rgba("effect/texture/020/004_sp_noize02.texture", size=128)
yy128, xx128 = np.mgrid[:128, :128]
sx128 = (xx128 + 0.5) / 128.0 * 2.0 - 1.0
sy128 = (yy128 + 0.5) / 128.0 * 2.0 - 1.0
# Golden-midpoint angular diamond-shard silhouette sculpted by 000_sp_hosei02_04 * 004_sp_noize02
r_dia = np.abs(sx128) * 1.46 + np.abs(sy128) * 0.98
dia_core = np.clip((0.70 - r_dia) / 0.24, 0.0, 1.0) ** 1.18
hs_m = np.clip((hs04[:, :, 3] / 0.45) ** 0.70, 0.0, 1.0)
nz_cut = np.clip((nz128[:, :, 3] - 0.16) / 0.48, 0.0, 1.0) ** 0.85
sf_raw = np.clip(dia_core * (0.50 + 0.72 * hs_m) * (0.38 + 0.85 * nz_cut), 0.0, 1.0)
sf_a = np.clip((sf_raw - 0.18) / 0.54, 0.0, 1.0) ** 0.90
sf_hi = np.clip((sf_a - 0.44) / 0.46, 0.0, 1.0)
textures["t_spark_flake"] = stex("t_spark_flake", np.stack([
    np.clip((0.94 + 0.06 * sf_hi) * (sf_a > 0.01), 0, 1),
    np.clip((0.36 + 0.58 * sf_hi) * (sf_a > 0.01), 0, 1),
    np.clip((0.98 + 0.02 * sf_hi) * (sf_a > 0.01), 0, 1),
    sf_a,
], axis=-1))

# 36. t_ink_burst_5473 (s99716: X3 5473 L14 017_ya_fire jet-black ink explosion tendrils!)
yf_raw = loader.load_rgba("effect/texture/006/017_ya_fire.texture")
yf_s = sample_wrap_bilinear(yf_raw, u512 * 1.5, v512, wrap_s=0, wrap_t=1)
yf_a = np.clip((yf_s[:, :, 3] - 0.06) / 0.62, 0.0, 1.0) ** 0.88
yf_a *= np.clip((v512 - 0.06) / 0.16, 0.0, 1.0) * np.clip((0.96 - v512) / 0.14, 0.0, 1.0)
yf_hi = np.clip((yf_s[:, :, 0] - 0.40) / 0.55, 0.0, 1.0)
textures["t_ink_burst_5473"] = stex("t_ink_burst_5473", np.stack([
    np.clip((0.08 + 0.16 * yf_hi) * yf_a, 0, 1),
    np.clip((0.03 + 0.08 * yf_hi) * yf_a, 0, 1),
    np.clip((0.18 + 0.24 * yf_hi) * yf_a, 0, 1),
    yf_a,
], axis=-1))

# 37. t_setsuna_kiseki (s99717: S3 dedicated Setsuna 5660 L16/L17 — sRGB-calibrated for S[Magic_Dagger] alpha=float_2*lum.r: opaque jet-dark ink body (0.38,0.12,0.26) + razor-thin combed white-lavender filaments (1.0,0.88,1.0)!)
bd01 = loader.load_rgba("effect/texture/016/024_border01.texture")
val2_res = np.asarray(Image.fromarray(np.clip(np.round(val2_raw * 255), 0, 255).astype(np.uint8)).resize((1024, 248), Image.Resampling.LANCZOS), dtype=np.float32) / 255.0
sh_s3 = sample_wrap_bilinear(a_shape, ku_b * 1.6, kv_b * 0.55, wrap_s=0, wrap_t=0)
bd_s3 = sample_wrap_bilinear(bd01, ku_b, kv_b, wrap_s=1, wrap_t=1)
sh_strand = np.clip((sh_s3[:, :, 3] - 0.10) / 0.78, 0.0, 1.0)
combed_wave = 0.5 + 0.5 * np.cos(2.0 * np.pi * (11.0 * kv_b + 0.26 * sh_strand))
feath_v = np.clip((kv_b - 0.03) / 0.14, 0.0, 1.0) * np.clip((0.98 - kv_b) / 0.18, 0.0, 1.0)
sk_body = np.clip(val2_res * (0.68 + 0.48 * sh_strand) * (0.48 + 0.52 * bd_s3[:, :, 3]) * 1.68, 0.0, 1.0) * feath_v
sk_a = np.clip((sk_body - 0.08) / 0.65, 0.0, 1.0)
# Confine bright lavender-white filaments STRICTLY to razor-thin combed ridges & outer arc (~28% area), leaving ~70% OPAQUE jet-dark ink body (sRGB 0.38 -> lin 0.12, saturated opaque by alpha_target=14.5!)
sk_blur = blur_arr(sk_body, 3.5)
sk_hi = np.clip((sk_body - sk_blur * 0.85) * 4.4, 0.0, 1.0)
sk_comb_ridge = (combed_wave ** 4.0) * np.clip((sk_body - 0.24) / 0.56, 0.0, 1.0)
sk_outer_edge = np.clip((kv_b - 0.66) / 0.26, 0.0, 1.0) ** 1.6 * np.clip((sk_body - 0.18) / 0.50, 0.0, 1.0) * 0.78
sk_bright = np.clip(np.maximum(sk_comb_ridge * 0.94 + sk_hi * 0.82, sk_outer_edge), 0.0, 1.0)
sk_top = np.stack([
    np.clip((0.39 + 0.61 * sk_bright) * sk_a, 0, 1),
    np.clip((0.16 + 0.74 * sk_bright) * sk_a, 0, 1),
    np.clip((0.26 + 0.74 * sk_bright) * sk_a, 0, 1),
    sk_a,
], axis=-1)
sk_atlas = np.zeros((512, 1024, 4), dtype=np.float32)
sk_atlas[0:248, :, :] = sk_top
textures["t_setsuna_kiseki"] = stex("t_setsuna_kiseki", sk_atlas)

# 38. t_sheath_ring (s99718: S4 5660 L28/L39/L40 crisp razor-thin concentric ROSE-MAGENTA / HOT-PINK spiraling ground rings!)
yr2 = loader.load_rgba("effect/texture/007/007_ya_ring2_mipmap.texture", size=512)
c18 = loader.load_rgba("effect/texture/000/018_circle_000.texture", size=512)
rr_s4 = np.sqrt((u512 * 2.0 - 1.0) ** 2 + (v512 * 2.0 - 1.0) ** 2)
th_s4 = np.arctan2(v512 * 2.0 - 1.0, u512 * 2.0 - 1.0)
# 4 razor-thin concentric rose-magenta spiral arcs matching Relink 3.72s sheathing ground rings!
ring_1 = np.exp(-((rr_s4 - 0.90) / 0.015) ** 2) * (0.45 + 0.55 * np.sin(th_s4 * 2.0 + 0.4))
ring_2 = np.exp(-((rr_s4 - 0.72) / 0.014) ** 2) * (0.42 + 0.58 * np.cos(th_s4 * 3.0 - 0.7))
ring_3 = np.exp(-((rr_s4 - 0.54) / 0.016) ** 2) * (0.48 + 0.52 * np.sin(th_s4 * 2.0 + 1.5))
ring_4 = np.exp(-((rr_s4 - 0.36) / 0.018) ** 2) * (0.55 + 0.45 * np.cos(th_s4 * 4.0 + 0.2))
yr_ring = np.clip((yr2[:, :, 3] - 0.14) / 0.58, 0.0, 1.0) ** 1.15 * 0.72
sr_rings = np.clip(ring_1 * 1.05 + ring_2 * 0.98 + ring_3 * 0.88 + ring_4 * 0.78, 0.0, 1.0)
sr_a = np.clip(np.maximum(yr_ring * (0.35 + 0.65 * c18[:, :, 3]), sr_rings), 0.0, 1.0)
sr_a *= np.clip((0.98 - rr_s4) / 0.04, 0.0, 1.0)
sr_hi = np.clip((sr_a - 0.48) / 0.48, 0.0, 1.0)
textures["t_sheath_ring"] = stex("t_sheath_ring", np.stack([
    np.clip((1.00 + 0.00 * sr_hi) * sr_a, 0, 1),
    np.clip((0.18 + 0.52 * sr_hi) * sr_a, 0, 1),
    np.clip((0.64 + 0.32 * sr_hi) * sr_a, 0, 1),
    sr_a,
], axis=-1))

# 39. t_charge_ink (s99719: S2 5640 L24/L25 ef0049 razor jagged dark-ink fragments + glowing lavender-white crystalline shard rims!)
ci_a = np.clip(((port512[:, :, 3] - 0.16) / 0.50), 0.0, 1.0) ** 1.02
ci_cut = np.clip((thnd[:, :, 3] - 0.08) / 0.52, 0.0, 1.0)
ci_mask = np.clip(ci_a * (0.30 + 0.70 * ci_cut) * 2.15, 0.0, 1.0)
ci_blur = blur_arr(ci_mask, 3.0)
ci_rim = np.clip(np.maximum(ci_cut * (1.0 - ci_a * 0.50) * 2.1, (ci_mask - ci_blur * 0.70) * 3.4), 0.0, 1.0)
ci_tot = np.clip(np.maximum(ci_mask, ci_rim), 0.0, 1.0)
textures["t_charge_ink"] = stex("t_charge_ink", np.stack([
    np.clip((0.04 + 0.94 * ci_rim) * ci_tot, 0, 1),
    np.clip((0.015 + 0.76 * ci_rim) * ci_tot, 0, 1),
    np.clip((0.12 + 0.88 * ci_rim) * ci_tot, 0, 1),
    ci_tot,
], axis=-1))

print(f"  Generated {len(textures)} textures in {TEX_OUT}")


# =====================================================================================
# 2. BUILD 21 NATIVE FLVER MESHES IN NR FXR LOCAL (dmy 900) SPACE
# =====================================================================================
print("=== 2. Building 21 native FLVER meshes ===")
meshes: dict[str, dict] = {}

# M1..M6: Proven Kyoka 1022 stack (reused at 1.0x for Xian 3 slashes & 3.5x for Setsuna 5660!)
g039 = loader.load_mesh("effect/primitive/039.epb")
v00, n00 = transform_relink_mesh(g039["positions"], g039["normals"], [0.5, 0.5, 0.0], [180, 180, 0], [0, -20, 0], [1.5, 1.0, 1.0])
v08, n08 = transform_relink_mesh(g039["positions"], g039["normals"], [0.5, 0.5, 0.0], [180, 180, 0], [0, 20, 0], [1.52, 0.70, 1.0])
p039_raw = np.asarray(g039["positions"], float).reshape(-1, 3) + np.array([0.5, 0.5, 0.0])
r039 = np.maximum(1e-6, np.hypot(p039_raw[:, 0], p039_raw[:, 2]))
r_exp = np.maximum(0.18, 1.0 + (r039 - 1.0) * 6.2)
p039_halo = np.stack([p039_raw[:, 0] * (r_exp / r039), p039_raw[:, 1] * 5.8, p039_raw[:, 2] * (r_exp / r039)], axis=-1) - np.array([0.5, 0.5, 0.0])
vh, nh = transform_relink_mesh(p039_halo, g039["normals"], [0.5, 0.5, 0.0], [180, 180, 0], [0, 0, 0], [1.51, 1.0, 1.0])
uv039 = np.asarray(g039["uvs"], float).reshape(-1, 2)
ix039 = np.asarray(g039["indices"], int)
nv039 = len(v00)
meshes["m_slash_core"] = finalize_mesh(
    np.vstack([v00, v08, vh]), np.vstack([n00, n08, nh]),
    np.vstack([
        np.stack([uv039[:, 0], uv039[:, 1] * (158.0 / 512.0)], axis=-1),
        np.stack([uv039[:, 0], (177.0 / 512.0) + uv039[:, 1] * (158.0 / 512.0)], axis=-1),
        np.stack([uv039[:, 0], (353.0 / 512.0) + uv039[:, 1] * (158.0 / 512.0)], axis=-1),
    ]),
    np.concatenate([ix039, ix039 + nv039, ix039 + 2 * nv039]),
)

g032 = loader.load_mesh("effect/primitive/032.epb")
v32, n32 = transform_relink_mesh(g032["positions"], g032["normals"], [0.5, 0.5, 0.0], [180, 180, 0], [0, 0, 0], [1.7, 1.7, 1.0])
uv032 = np.asarray(g032["uvs"], float).reshape(-1, 2)
uv32_core = np.stack([uv032[:, 1], uv032[:, 0] * (246.0 / 512.0)], axis=-1)
uv32_halo = np.stack([uv032[:, 1], (266.0 / 512.0) + uv032[:, 0] * (244.0 / 512.0)], axis=-1)
p032_raw = np.asarray(g032["positions"], float).reshape(-1, 3) + np.array([0.5, 0.5, 0.0])
r032 = np.maximum(1e-6, np.hypot(p032_raw[:, 0], p032_raw[:, 2]))
ang_exp = np.arctan2(p032_raw[:, 0], p032_raw[:, 2]) * 1.18
r32_exp = np.maximum(0.02, 0.65 + (r032 - 0.65) * 3.65)
p032_hxz = np.stack([np.sin(ang_exp) * r32_exp, p032_raw[:, 1], np.cos(ang_exp) * r32_exp], axis=-1) - np.array([0.5, 0.5, 0.0])
v32_hxz, n32_hxz = transform_relink_mesh(p032_hxz, g032["normals"], [0.5, 0.5, 0.0], [180, 180, 0], [0, 0, 0], [1.7, 1.7, 1.0])
p032_hy = np.stack([np.sin(ang_exp) * 0.78, (uv032[:, 0] - 0.5) * 0.73, np.cos(ang_exp) * 0.78], axis=-1) - np.array([0.5, 0.5, 0.0])
n32_rad = np.stack([np.sin(ang_exp), np.zeros_like(r032), np.cos(ang_exp)], axis=-1)
v32_hy, n32_hy = transform_relink_mesh(p032_hy, n32_rad, [0.5, 0.5, 0.0], [180, 180, 0], [0, 0, 0], [1.7, 1.7, 1.0])
ix032 = np.asarray(g032["indices"], int)
nv032 = len(v32)
meshes["m_slash_ribbon"] = finalize_mesh(
    np.vstack([v32, v32_hxz, v32_hy]), np.vstack([n32, n32_hxz, n32_hy]),
    np.vstack([uv32_core, uv32_halo, uv32_halo]),
    np.concatenate([ix032, ix032 + nv032, ix032 + 2 * nv032]),
)

g110 = loader.load_mesh("ef0110")
v110, n110 = transform_relink_mesh(g110["positions"], g110["normals"], [0, 0, 0], [0, 0, 0], [180, 120, 0], [2.0, 1.5, 2.0], parent_rot_deg=[0, 200, 0], parent_scale=0.8)
meshes["m_slash_niji"] = finalize_mesh(v110, n110, g110["uvs"], g110["indices"])

g111 = loader.load_mesh("ef0111")
v111, n111 = transform_relink_mesh(g111["positions"], g111["normals"], [0, 0, 0], [0, 0, 0], [180, 120, 0], [2.0, 1.0, 2.0], parent_rot_deg=[0, 200, 0], parent_scale=0.8)
meshes["m_slash_dark"] = finalize_mesh(v111, n111, g111["uvs"], g111["indices"])

g16 = loader.load_mesh("ef0016")
vc16 = np.asarray(g16["colors_u8"], float).reshape(-1, 4)[:, 3] / 255.0
v16, n16 = transform_relink_mesh(g16["positions"], g16["normals"], [0, 0, 0], [0, -50, 0], [0, 0, 95], [0.40, 1.80, 1.80])
meshes["m_slash_aura"] = finalize_mesh(v16, n16, g16["uvs"], g16["indices"], vc16)

g18 = loader.load_mesh("ef0018")
vc18 = np.asarray(g18["colors_u8"], float).reshape(-1, 4)[:, 3] / 255.0
v18, n18 = transform_relink_mesh(g18["positions"], g18["normals"], [0, 0, 0], [0, 0, 90], [-60, 0, 0], [1.5 * 1.23, 2.23 * 1.23, 2.23 * 1.23], parent_rot_deg=[0, 200, 0], parent_scale=0.8)
meshes["m_slash_sonic"] = finalize_mesh(v18, n18, g18["uvs"], g18["indices"], vc18)

# M7: m_muzzle_fan (5472/5473 L13: 6x ef007e arranged in EMFW 300° fan around launch axis — LONG SHARP JET-BLACK INK SPIKES!)
g7e = loader.load_mesh("ef007e")
vc7e = np.asarray(g7e.get("colors_u8", np.full((len(g7e["positions"]) // 3, 4), 255)), float).reshape(-1, 4)[:, 3] / 255.0
uv7e = np.asarray(g7e["uvs"], float).reshape(-1, 2)
ix7e = np.asarray(g7e["indices"], int)
nv7e = len(uv7e)
vs_mf, ns_mf, uvs_mf, vcs_mf, ixs_mf = [], [], [], [], []
for k in range(6):
    ang_y = 50.0 + k * 50.0  # EMFW start=50°, span=300° across 6 blades
    vk, nk = transform_relink_mesh(
        g7e["positions"], g7e["normals"], [0.0, 0.0, 0.0],
        [0.0, ang_y, 0.0], [90.0, 0.0, 0.0], [4.4, 5.2, 2.8],
        parent_rot_deg=[-80.0, 0.0, 0.0], pos_offset=[0.0, 0.3, 0.7],
    )
    vs_mf.append(vk); ns_mf.append(nk); uvs_mf.append(uv7e); vcs_mf.append(vc7e); ixs_mf.append(ix7e + k * nv7e)
meshes["m_muzzle_fan"] = finalize_mesh(np.vstack(vs_mf), np.vstack(ns_mf), np.vstack(uvs_mf), np.concatenate(ixs_mf), np.concatenate(vcs_mf))

# M8: m_muzzle_wind (5472/5473 L14 ef0046 + L15 ef0040 wispy shockwave under emmvR=[-80,0,0]; L17 is invisible sh=(1,0) distortion!)
g46 = loader.load_mesh("ef0046")
g40 = loader.load_mesh("ef0040")
g05 = loader.load_mesh("ef0005")
v46, n46 = transform_relink_mesh(g46["positions"], g46["normals"], [0, 0, 0], [-90, 0, 0], [90, 0, 0], [0.55, 1.0, 0.55], parent_rot_deg=[-80, 0, 0], pos_offset=[0, 0.5, 0])
v40, n40 = transform_relink_mesh(g40["positions"], g40["normals"], [0, 0, 0], [-90, 0, 0], [90, 0, 0], [1.4, 2.0, 1.4], parent_rot_deg=[-80, 0, 0], pos_offset=[0, 0, 0.5])
uv46 = np.asarray(g46["uvs"], float).reshape(-1, 2)
uv40 = np.asarray(g40["uvs"], float).reshape(-1, 2)
uv05 = np.asarray(g05["uvs"], float).reshape(-1, 2)
ix46, ix40, ix05 = np.asarray(g46["indices"], int), np.asarray(g40["indices"], int), np.asarray(g05["indices"], int)
meshes["m_muzzle_wind"] = finalize_mesh(
    np.vstack([v46, v40]), np.vstack([n46, n40]),
    np.vstack([uv46, uv40]),
    np.concatenate([ix46, ix40 + len(v46)]),
)

# M9: m_shot_dark (1000 L04 dark plum shell + L08 trailing flame plume — split-V atlas, NO L07 distortion!)
def shot_1000_xform(g, pivot, emmv_r, move_r, local_s, emmv_p=(0.0, 0.0, 0.0)):
    """Exact 1000 L00 parent transform: S_parent = diag(0.2, 1.2, 3.4), R_parent = R_x(-90°)."""
    v = np.asarray(g["positions"], float).reshape(-1, 3) + np.asarray(pivot, float)
    R_loc = euler_zyx_mat(emmv_r) @ euler_zyx_mat(move_r)
    v_in_p = (R_loc @ (np.diag(local_s) @ v.T)).T + np.asarray(emmv_p, float)
    M_p = C_MIR @ euler_zyx_mat([-90.0, 0.0, 0.0]) @ np.diag([0.2, 1.2, 3.4])
    v_out = (M_p @ v_in_p.T).T
    if g.get("normals") is not None:
        M_tot = M_p @ R_loc @ np.diag(local_s)
        n_out = (np.linalg.inv(M_tot).T @ np.asarray(g["normals"], float).reshape(-1, 3).T).T
        nl = np.linalg.norm(n_out, axis=1, keepdims=True)
        n_out = np.where(nl > 1e-10, n_out / np.maximum(nl, 1e-10), np.array([0.0, 1.0, 0.0]))
    else:
        n_out = None
    return v_out, n_out

v_s4, n_s4 = shot_1000_xform(g05, [0, -1, 0], [180, 0, 0], [0, 0, 0], [1.8, 3.0, 1.0], [0, 0.02, 0])
v_s8, n_s8 = shot_1000_xform(g05, [0, -1, 0], [180, 0, 0], [0, 0, 0], [1.3, 9.0, 2.0])
uv05_top = np.stack([uv05[:, 0], uv05[:, 1] * (246.0 / 512.0)], axis=-1)
uv05_bot = np.stack([uv05[:, 0], (266.0 / 512.0) + uv05[:, 1] * (244.0 / 512.0)], axis=-1)
meshes["m_shot_dark"] = finalize_mesh(
    np.vstack([v_s4, v_s8]), np.vstack([n_s4, n_s8]),
    np.vstack([uv05_top, uv05_bot]), np.concatenate([ix05, ix05 + len(v_s4)]),
)

# M10: m_shot_core (1000 L05 ONLY: razor electric-violet curved crescent leading rim!)
v_s5, n_s5 = shot_1000_xform(g05, [0, -1, 0], [180, 0, 0], [0, 0, 0], [1.4, 3.0, 1.30])
meshes["m_shot_core"] = finalize_mesh(v_s5, n_s5, uv05, ix05)

# M11: m_shot_ribs (1000 L03 ef007e x5 bold serrated dark radial ink spikes [w=6.2, h=3.4] + L06 ef0046 shockwave ring!)
vs_sr, ns_sr, uvs_sr, ixs_sr = [], [], [], []
off_sr = 0
for ang_y in (-34.0, -17.0, 0.0, 17.0, 34.0):
    vr, nr = shot_1000_xform(g7e, [0, 0.1, 0], [0, ang_y, 0], [92, 0, 0], [6.2, 3.4, 1.55])
    vs_sr.append(vr); ns_sr.append(nr); uvs_sr.append(uv7e); ixs_sr.append(ix7e + off_sr)
    off_sr += len(vr)
vw, nw = shot_1000_xform(g46, [0, 0, 0], [-90, 0, 0], [90, 0, 0], [2.8, 2.0, 1.0], [0, 0.5, 0])
vs_sr.append(vw); ns_sr.append(nw); uvs_sr.append(uv46); ixs_sr.append(ix46 + off_sr)
meshes["m_shot_ribs"] = finalize_mesh(np.vstack(vs_sr), np.vstack(ns_sr), np.vstack(uvs_sr), np.concatenate(ixs_sr))

# M12..M21: Setsuna Charge, Giant Slash Outer Rings, Delayed Burst, Ground Ripple
g065 = loader.load_mesh("effect/primitive/065.epb")
v65, n65 = transform_relink_mesh(g065["positions"], g065["normals"], [0.5, 0.6, 0.0], [0, 0, 0], [0, 0, 0], [2.5, 0.18, 2.5], pos_offset=[0, 0.12, 0])
meshes["m_charge_swirl"] = finalize_mesh(v65, n65, g065["uvs"], g065["indices"])

g2f = loader.load_mesh("ef002f")
v2f, n2f = transform_relink_mesh(g2f["positions"], g2f["normals"], [0, 0, 0], [0, 0, 0], [0, 0, 0], [1.0, 0.70, 1.0])
meshes["m_charge_vortex"] = finalize_mesh(v2f, n2f, g2f["uvs"], g2f["indices"])

g06 = loader.load_mesh("ef0006")
v06, n06 = transform_relink_mesh(g06["positions"], g06["normals"], [0, 0, 0], [0, 0, 0], [0, 0, 0], [0.90, 0.70, 0.90])
meshes["m_charge_funnel"] = finalize_mesh(v06, n06, g06["uvs"], g06["indices"])

g037 = loader.load_mesh("effect/primitive/037.epb")
uv037 = np.asarray(g037["uvs"], float).reshape(-1, 2)
ix037 = np.asarray(g037["indices"], int)
vs_lt, ns_lt, uvs_lt, ixs_lt = [], [], [], []
for k in range(3):
    vl, nl = transform_relink_mesh(g037["positions"], g037["normals"], [0.5, -0.5, 0.0], [0, k * 120.0, 0], [180, 110, 0], [1.3, 1.1, 1.3], pos_offset=[0, 0.15, 0])
    vs_lt.append(vl); ns_lt.append(nl); uvs_lt.append(uv037); ixs_lt.append(ix037 + k * len(vl))
meshes["m_charge_lightning"] = finalize_mesh(np.vstack(vs_lt), np.vstack(ns_lt), np.vstack(uvs_lt), np.concatenate(ixs_lt))

g035 = loader.load_mesh("effect/primitive/035.epb")
v35, n35 = transform_relink_mesh(g035["positions"], g035["normals"], [0.5, 0.5, 0.0], [0, 0, 0], [0, 0, 0], [1.8, 1.8, 1.8])
meshes["m_charge_dome"] = finalize_mesh(v35, n35, g035["uvs"], g035["indices"])

# M17: m_charge_pillar (S1: 5620 L17-18 / 5640 L18-19 8 tall narrow vertical crossed light shafts shooting straight up 11-15m above character!)
def make_pillar_shafts_mesh():
    shaft_specs = [
        # (radius, angle_deg, width, y0, height) — slender crisp vertical light beams matching Relink 5640 L18/L19!
        (0.24,   0.0, 0.22, 0.10, 14.5),
        (0.56,  52.0, 0.18, 0.15, 13.0),
        (0.82, 108.0, 0.20, 0.10, 12.2),
        (0.42, 162.0, 0.21, 0.20, 13.8),
        (0.95, 214.0, 0.17, 0.15, 11.4),
        (0.68, 268.0, 0.20, 0.12, 13.2),
        (1.12, 318.0, 0.16, 0.20, 10.8),
        (0.06,  30.0, 0.26, 0.05, 15.2),
    ]
    vs, ns, uvs, ixs = [], [], [], []
    base = 0
    for rad, ang_d, width, y0, h in shaft_specs:
        cx = rad * math.cos(math.radians(ang_d))
        cz = rad * math.sin(math.radians(ang_d))
        hw = 0.5 * width
        for q_ang in (ang_d, ang_d + 90.0):
            ca = math.cos(math.radians(q_ang))
            sa = math.sin(math.radians(q_ang))
            nx, nz = -sa, ca
            # 4 vertical segments per shaft so curvature/fade is clean
            segs_v = 4
            for iv in range(segs_v + 1):
                vv = iv / segs_v
                yy = y0 + h * vv
                taper = 1.0 - 0.18 * vv
                vs.append([cx - hw * taper * ca, yy, cz - hw * taper * sa])
                ns.append([nx, 0.0, nz])
                uvs.append([0.0, vv])
                vs.append([cx + hw * taper * ca, yy, cz + hw * taper * sa])
                ns.append([nx, 0.0, nz])
                uvs.append([1.0, vv])
            for iv in range(segs_v):
                r0 = base + iv * 2
                r1 = r0 + 2
                ixs.extend([r0, r0 + 1, r1 + 1, r0, r1 + 1, r1])
            base += (segs_v + 1) * 2
    return finalize_mesh(np.asarray(vs, float), np.asarray(ns, float), np.asarray(uvs, float), np.asarray(ixs, int))

meshes["m_charge_pillar"] = make_pillar_shafts_mesh()

# M18: m_setsuna_dark_sweep (s99558: exact Relink 5660 L16/L17 032.epb scale [1.7,1.7,1.0] verified via __inspectState + sleek bevel rim — ZERO 3.65x halo!)
v32_s, n32_s = transform_relink_mesh(g032["positions"], g032["normals"], [0.5, 0.5, 0.0], [180, 180, 0], [0, 0, 0], [1.7, 1.7, 1.0])
p032_vrim = np.stack([p032_raw[:, 0], (uv032[:, 0] - 0.5) * 0.42, p032_raw[:, 2]], axis=-1) - np.array([0.5, 0.5, 0.0])
# Share vertical-axis normal with main ribbon so grazing Fresnel boosts behind-view bevel consistently with main disk!
v32_vrim, n32_vrim = transform_relink_mesh(p032_vrim, g032["normals"], [0.5, 0.5, 0.0], [180, 180, 0], [0, 0, 0], [1.7, 1.7, 1.0])
meshes["m_setsuna_dark_sweep"] = finalize_mesh(
    np.vstack([v32_s, v32_vrim]), np.vstack([n32_s, n32_vrim]),
    np.vstack([uv32_core, uv32_core]),
    np.concatenate([ix032, ix032 + nv032]),
)

# M19: m_setsuna_outer_ring (5660 L22 033.epb lingering 100f outer electric-indigo ring + wide bloom shell, swapped UVs like 032.epb!)
g033 = loader.load_mesh("effect/primitive/033.epb")
v33, n33 = transform_relink_mesh(g033["positions"], g033["normals"], [0.5, 0.5, 0.0], [180, 180, 0], [0, -90, 0], [1.52, 1.50, 1.52])
uv033 = np.asarray(g033["uvs"], float).reshape(-1, 2)
ix033 = np.asarray(g033["indices"], int)
nv033 = len(v33)
# Swap u<->v on 033.epb just like 032.epb! TOP=crisp streak ring, BOT=wide flared blue bloom halo
uv33_top = np.stack([uv033[:, 1], uv033[:, 0] * (246.0 / 512.0)], axis=-1)
uv33_bot = np.stack([uv033[:, 1], (266.0 / 512.0) + uv033[:, 0] * (244.0 / 512.0)], axis=-1)
p033_raw = np.asarray(g033["positions"], float).reshape(-1, 3) + np.array([0.5, 0.5, 0.0])
r033 = np.maximum(1e-6, np.hypot(p033_raw[:, 0], p033_raw[:, 2]))
r33_exp = np.maximum(0.10, 0.90 + (r033 - 0.90) * 3.80)
p033_halo = np.stack([p033_raw[:, 0] * (r33_exp / r033), p033_raw[:, 1] * 2.8, p033_raw[:, 2] * (r33_exp / r033)], axis=-1) - np.array([0.5, 0.5, 0.0])
v33_h, n33_h = transform_relink_mesh(p033_halo, g033["normals"], [0.5, 0.5, 0.0], [180, 180, 0], [0, -90, 0], [1.54, 1.50, 1.54])
meshes["m_setsuna_outer_ring"] = finalize_mesh(
    np.vstack([v33, v33_h]), np.vstack([n33, n33_h]),
    np.vstack([uv33_top, uv33_bot]), np.concatenate([ix033, ix033 + nv033]),
)

# M20: m_burst_cut (1992 L01+L03 horizontal ground-parallel soft radial glow disk at y=+0.35m with quadratic rim fade -> ZERO hard rim!)
def make_soft_disk_mesh(radius: float, segs: int = 36, rings: int = 8, y_off: float = 0.0, falloff_pow: float = 2.2):
    verts, nrms, uvs, vcs, ixs = [[0.0, y_off, 0.0]], [[0.0, 1.0, 0.0]], [[0.5, 0.5]], [1.0], []
    for ri in range(1, rings + 1):
        frac = ri / rings
        rr = radius * frac
        va = float((1.0 - frac) ** falloff_pow)
        for si in range(segs):
            ang = 2.0 * math.pi * si / segs
            ca, sa = math.cos(ang), math.sin(ang)
            verts.append([rr * ca, y_off, rr * sa])
            nrms.append([0.0, 1.0, 0.0])
            uvs.append([0.5 + 0.5 * frac * ca, 0.5 + 0.5 * frac * sa])
            vcs.append(va)
    for si in range(segs):
        ixs.extend([0, 1 + si, 1 + (si + 1) % segs])
    for ri in range(1, rings):
        b0 = 1 + (ri - 1) * segs
        b1 = 1 + ri * segs
        for si in range(segs):
            sn = (si + 1) % segs
            ixs.extend([b0 + si, b1 + si, b1 + sn, b0 + si, b1 + sn, b0 + sn])
    return finalize_mesh(np.asarray(verts, float), np.asarray(nrms, float), np.asarray(uvs, float), np.asarray(ixs, int), np.asarray(vcs, float))

meshes["m_burst_cut"] = make_soft_disk_mesh(5.4, segs=36, rings=10, y_off=-0.35, falloff_pow=1.65)

# M21: m_water_ripple (smooth-feathered horizontal ground shockwave ring matching Relink L12/L37!)
meshes["m_water_ripple"] = make_soft_disk_mesh(3.6, segs=36, rings=10, y_off=0.0, falloff_pow=0.45)

# M22: m_xian_ink_burst (s99562: X3 5473 L14 ef0005 jet-black ink explosion dome + crossed shell at emmvP=[0,0.4,0]!)
v_ib1, n_ib1 = transform_relink_mesh(g05["positions"], g05["normals"], [0, -0.5, 0], [180, 0, 0], [0, 0, 0], [1.45, 1.75, 1.45], pos_offset=[0, 0.65, 0.40])
v_ib2, n_ib2 = transform_relink_mesh(g05["positions"], g05["normals"], [0, -0.5, 0], [180, 90, 0], [22, 0, 0], [1.65, 1.45, 1.65], pos_offset=[0, 0.85, 0.30])
meshes["m_xian_ink_burst"] = finalize_mesh(
    np.vstack([v_ib1, v_ib2]), np.vstack([n_ib1, n_ib2]),
    np.vstack([uv05, uv05]), np.concatenate([ix05, ix05 + len(v_ib1)]),
)

# M23: m_setsuna_charge_ink (s99563: S2 5640 L24/L25 ef0049 jagged dark-ink + crystalline shard ring!)
g49 = loader.load_mesh("ef0049")
uv49 = np.asarray(g49["uvs"], float).reshape(-1, 2)
ix49 = np.asarray(g49["indices"], int)
vs_ci, ns_ci, uvs_ci, ixs_ci = [], [], [], []
for k, ang_y in enumerate((0.0, 90.0, 180.0, 270.0)):
    vci, nci = transform_relink_mesh(g49["positions"], g49["normals"], [0, 0, 0], [0, ang_y, 0], [0, 0, 0], [1.25, 0.85, 1.25], pos_offset=[0, 0.14, 0])
    vs_ci.append(vci); ns_ci.append(nci); uvs_ci.append(uv49); ixs_ci.append(ix49 + k * len(vci))
meshes["m_setsuna_charge_ink"] = finalize_mesh(np.vstack(vs_ci), np.vstack(ns_ci), np.vstack(uvs_ci), np.concatenate(ixs_ci))

# M24: m_setsuna_sheath_ring (s99564: S4 5660 L28/L39/L40 crisp thin concentric rose-magenta ground rings!)
meshes["m_setsuna_sheath_ring"] = make_soft_disk_mesh(3.1, segs=40, rings=10, y_off=0.05, falloff_pow=0.18)

for mk, mv in meshes.items():
    print(f"  {mk:22s}: verts={mv['vertices']:5d} tris={mv['triangles']:5d}")


# =====================================================================================
# 3. DEFINE GROUPS (SHARED 1022 + XIAN MUZZLE/SHOT + SETSUNA CHARGE/SLASH/BURST)
# =====================================================================================
groups: list[dict] = []


def add_group(g: dict):
    groups.append(normalize_group(g, len(groups)))


# --- 3A. Shared 1022 / 5660 Core Slash Models (proven Kyoka calibrated values!) ---

def ribbon_color_shift(u):
    w = float(np.clip((u - 0.12) / 0.33, 0.0, 1.0))
    return [1.16 * (1.0 - w) + 0.74 * w, 1.04 * (1.0 - w) + 0.78 * w, 0.92 * (1.0 - w) + 1.04 * w]


add_group({
    "key": "slash_ribbon", "est": "1022", "kind": "slash", "mesh": "m_slash_ribbon",
    "program": "magic_dagger", "blend": "alpha", "cullBack": False, "drawOrder": 10,
    "textures": {"tex1": "t_noise_burn", "tex2": "t_slash_kiseki", "tex3": "t_slash_flash", "tex4": "t_flow_normal"},
    "statics": magic_dagger_statics(
        colA_lin=(0.0840, 0.0475, 0.188), strA=0.95,
        colB_lin=(0.220, 0.120, 0.168), strB=0.30,
        emis=0.38, alpha_target=1.28,
        flow_str=0.004, flow_spd=0.08, fres=(0.45, 1.54), fres_pow=1.8,
    ),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.28, "staticOrientationBaked": True, "rotationOrder": "YXZ"},
    "frames": make_frames(
        0.28,
        alpha_fn=lambda u: 0.640 * relink_exp_fade(u * 0.28, 4.1, 0.75) * (1.0 - max(0.0, (u - 0.85) / 0.15)),
        thr_fn=lambda u: 0.0,
        strA_fn=lambda u: 0.95 * relink_exp_fade(u * 0.28, 4.1, 0.83),
        strB_fn=lambda u: 0.30 * relink_exp_fade(u * 0.28, 1.5, 0.44),
        emis_fn=lambda u: 0.19 + 0.32 * relink_exp_fade(u * 0.28, 2.6, 0.74),
        color_fn=ribbon_color_shift,
    ),
})

add_group({
    "key": "slash_niji", "est": "1022", "kind": "slash", "mesh": "m_slash_niji",
    "program": "magic_dagger", "blend": "alpha", "cullBack": False, "drawOrder": 20,
    "textures": {"tex1": "t_noise_erosion", "tex2": "t_niji_ring", "tex3": "t_niji_ring", "tex4": "t_flow_normal"},
    "statics": magic_dagger_statics(colA_lin=(0.0426, 0.0370, 0.0555), strA=0.95, colB_lin=(0, 0, 0), strB=0, emis=0, alpha_target=1.18, flow_str=0.002, flow_spd=0.05),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.28, "staticOrientationBaked": True, "rotationOrder": "YXZ"},
    "frames": make_frames(0.28, alpha_fn=lambda u: 0.455 * l09_parent_alpha(u * 0.28), thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.95, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.0),
})

add_group({
    "key": "slash_dark", "est": "1022", "kind": "slash", "mesh": "m_slash_dark",
    "program": "magic_dagger", "blend": "alpha", "cullBack": False, "drawOrder": 25,
    "textures": {"tex1": "t_noise_erosion", "tex2": "t_aura_fire", "tex3": "t_aura_fire", "tex4": "t_flow_normal"},
    "statics": magic_dagger_statics(colA_lin=(0.0048, 0.0007, 0.0040), strA=0.95, colB_lin=(0, 0, 0), strB=0, emis=0, alpha_target=0.50, flow_str=0, flow_spd=0, fres=(1.24, 0.64), fres_pow=1.8),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.28, "staticOrientationBaked": True, "rotationOrder": "YXZ"},
    "frames": make_frames(0.28, alpha_fn=lambda u: 0.85 * l09_parent_alpha(u * 0.28), thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.95, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.0),
})

add_group({
    "key": "slash_sonic", "est": "1022", "kind": "slash", "mesh": "m_slash_sonic",
    "program": "magic_dagger", "blend": "alpha", "cullBack": False, "drawOrder": 35,
    "textures": {"tex1": "t_noise_erosion", "tex2": "t_sonic_ring", "tex3": "t_sonic_ring", "tex4": "t_flow_normal"},
    "statics": magic_dagger_statics(colA_lin=(0.0010, 0.0002, 0.0018), strA=0.95, colB_lin=(0, 0, 0), strB=0, emis=0, alpha_target=1.60, flow_str=0, flow_spd=0),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.28, "staticOrientationBaked": True, "rotationOrder": "YXZ"},
    "frames": make_frames(0.28, alpha_fn=lambda u: 0.95 * l09_parent_alpha(u * 0.28), thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.95, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.0),
})

add_group({
    "key": "slash_core", "est": "1022", "kind": "slash", "mesh": "m_slash_core",
    "program": "magic_dagger", "blend": "add", "cullBack": False, "drawOrder": 45,
    "textures": {"tex1": "t_noise_erosion", "tex2": "t_slash_core", "tex3": "t_slash_spark", "tex4": "t_flow_normal"},
    "statics": magic_dagger_statics(colA_lin=(0.0292, 0.0215, 0.104), strA=0.95, colB_lin=(0.0225, 0.0160, 0.078), strB=0.45, emis=0.28, alpha_target=1.24, flow_str=0.006, flow_spd=0.10, scrollM=(-0.18, -0.08)),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.220, "staticOrientationBaked": True, "rotationOrder": "YXZ"},
    "frames": make_frames(
        0.220,
        alpha_fn=lambda u: 0.64 * relink_exp_fade(u * 0.220, 5.0, 0.85) * (1.0 - max(0.0, (u - 0.82) / 0.18)),
        thr_fn=lambda u: 0.0 if u <= 0.40 else 0.72 * ((u - 0.40) / 0.60) ** 1.20,
        strA_fn=lambda u: 0.95 * relink_exp_fade(u * 0.220, 5.0, 0.86),
        strB_fn=lambda u: 0.45 * relink_exp_fade(u * 0.220, 4.5, 0.85),
        emis_fn=lambda u: 0.35 + 0.55 * relink_exp_fade(u * 0.220, 4.0, 0.78),
    ),
})

def l05_expand_scale(u, life=0.165):
    f = u * life * 60.0
    s_radial = 1.0 + (0.10 * 0.97 * (1.0 - 0.97 ** f) / 0.03) / 1.80
    s_thick = 1.0 + (0.03 * f) / 0.40
    return [s_radial, min(2.20, s_thick), s_radial]

l05_spin_curve = [(t, -ang) for t, ang in damped_spin_samples(10.0, 0.975, 0.20)]

add_group({
    "key": "slash_aura", "est": "1022", "kind": "slash", "mesh": "m_slash_aura",
    "program": "magic_dagger", "blend": "alpha", "cullBack": False, "drawOrder": 8,
    "textures": {"tex1": "t_noise_burn", "tex2": "t_aura_ribbon", "tex3": "t_aura_fire", "tex4": "t_flow_normal"},
    "statics": magic_dagger_statics(colA_lin=(0.012, 0.0080, 0.036), strA=0.95, colB_lin=(0, 0, 0), strB=0, emis=0, alpha_target=1.22, flow_str=0.006, flow_spd=0.08, scrollA=(0.0, 0.14)),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.165, "staticOrientationBaked": True, "rotationOrder": "YXZ", "extraSpinCurveY": l05_spin_curve},
    "frames": make_frames(
        0.165,
        alpha_fn=lambda u: 0.146 * relink_exp_fade(u * 0.165, 3.0, 0.62) * (1.0 - max(0.0, (u - 0.85) / 0.15)),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.95, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.0,
        scale_fn=lambda u: l05_expand_scale(u, 0.165),
    ),
})

# --- 3B. Xian Muzzle & Flying Crescent 1000 Models (balanced jet-black spikes + crisp torn flames + sheer bloom!) ---

add_group({
    "key": "muzzle_fan", "est": "5472", "kind": "x_muzzle", "mesh": "m_muzzle_fan",
    "program": "magic_dagger", "blend": "alpha", "cullBack": False, "drawOrder": 28,
    "textures": {"tex1": "t_noise_erosion", "tex2": "t_shot_ribs", "tex3": "t_shot_ribs", "tex4": "t_flow_normal"},
    # Relink 5472/5473 L13 ef007e rgba=[0.25,0.10,0.40,1.1] -> LONG RAZOR JET-BLACK/DEEP-PLUM SERRATED RADIAL SPIKES!
    "statics": magic_dagger_statics(colA_lin=(0.0040, 0.0012, 0.0085), strA=0.96, colB_lin=(0, 0, 0), strB=0, emis=0.0, alpha_target=1.52, flow_str=0.002, flow_spd=0.06),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.34, "staticOrientationBaked": True, "rotationOrder": "YXZ"},
    "frames": make_frames(
        0.34,
        alpha_fn=lambda u: 0.74 * relink_exp_fade(u * 0.34, 3.0, 0.90) * (1.0 - max(0.0, (u - 0.80) / 0.20)),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.96, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.0,
        scale_fn=lambda u: [1.0 + 1.80 * (1.0 - 0.86 ** (u * 20.0)), 1.0 + 1.10 * (1.0 - 0.92 ** (u * 20.0)), 1.0 + 1.80 * (1.0 - 0.86 ** (u * 20.0))],
    ),
})

add_group({
    "key": "muzzle_wind", "est": "5472", "kind": "x_muzzle", "mesh": "m_muzzle_wind",
    "program": "magic_dagger", "blend": "alpha", "cullBack": False, "drawOrder": 22,
    "textures": {"tex1": "t_noise_burn", "tex2": "t_shot_wind", "tex3": "t_shot_wind", "tex4": "t_flow_normal"},
    # Relink 5472/5473 L14/L15 crisp delicate translucent lavender-white radial shock streaks!
    "statics": magic_dagger_statics(colA_lin=(0.0185, 0.0102, 0.0380), strA=0.92, colB_lin=(0, 0, 0), strB=0, emis=0.02, alpha_target=0.88, flow_str=0.005, flow_spd=0.14, scrollA=(0.0, -0.45)),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.40, "staticOrientationBaked": True, "rotationOrder": "YXZ"},
    "frames": make_frames(
        0.40,
        alpha_fn=lambda u: 0.39 * relink_exp_fade(u * 0.40, 3.0, 0.88) * (1.0 - max(0.0, (u - 0.80) / 0.20)),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.92, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.02,
        scale_fn=lambda u: [0.95 + 1.15 * (u ** 0.55), 0.95 + 0.55 * u, 0.95 + 1.15 * (u ** 0.55)],
    ),
})

add_group({
    "key": "xian_ink_burst", "est": "5473", "kind": "x_muzzle", "mesh": "m_xian_ink_burst",
    "program": "magic_dagger", "blend": "alpha", "cullBack": False, "drawOrder": 32,
    "textures": {"tex1": "t_noise_burn", "tex2": "t_ink_burst_5473", "tex3": "t_ink_burst_5473", "tex4": "t_flow_normal"},
    # X3: Relink 5473 L14 ef0005 + 017_ya_fire rgba=[0.02,0.012,0.03,5.0] JET-BLACK INK EXPLOSION at 1.567s (cleanly fades by 1.68s)!
    "statics": magic_dagger_statics(colA_lin=(0.0024, 0.0010, 0.0050), strA=0.98, colB_lin=(0, 0, 0), strB=0, emis=0.0, alpha_target=1.65, flow_str=0.004, flow_spd=0.14),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.26, "staticOrientationBaked": True, "rotationOrder": "YXZ"},
    "frames": make_frames(
        0.26,
        alpha_fn=lambda u: 0.84 * env_in_out(u, 0.02, 0.50) * (1.0 - max(0.0, (u - 0.62) / 0.38)),
        thr_fn=lambda u: 0.0 if u <= 0.35 else 0.78 * ((u - 0.35) / 0.65),
        strA_fn=lambda u: 0.98, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.0,
        scale_fn=lambda u: [0.85 + 1.10 * (u ** 0.55), 0.75 + 1.35 * (u ** 0.50), 0.85 + 1.10 * (u ** 0.55)],
    ),
})

add_group({
    "key": "shot_dark", "est": "1000", "kind": "x_shot", "mesh": "m_shot_dark",
    "program": "magic_dagger", "blend": "alpha", "cullBack": False, "drawOrder": 30,
    "textures": {"tex1": "t_noise_burn", "tex2": "t_shot_dark", "tex3": "t_shot_dark", "tex4": "t_flow_normal"},
    # TOP band (L04) jet-black ink; BOT band (L08) high-contrast fiery torn flame spines (emis=0.11 -> balanced RGB/dBg & obl std>=0.75!)
    "statics": magic_dagger_statics(colA_lin=(0.0218, 0.0082, 0.0490), strA=0.97, colB_lin=(0, 0, 0), strB=0, emis=0.11, alpha_target=1.32, flow_str=0.005, flow_spd=0.14, scrollA=(0.0, 0.0)),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.52, "staticOrientationBaked": True, "rotationOrder": "YXZ"},
    "frames": make_frames(
        0.52,
        alpha_fn=lambda u: 0.72 * env_in_out(u, 0.005, 0.82),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.97, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.11,
    ),
})

add_group({
    "key": "shot_core", "est": "1000", "kind": "x_shot", "mesh": "m_shot_core",
    "program": "magic_dagger", "blend": "add", "cullBack": False, "drawOrder": 48,
    "textures": {"tex1": "t_noise_erosion", "tex2": "t_shot_core", "tex3": "t_shot_core", "tex4": "t_flow_normal"},
    # Razor serrated HDR electric-violet-blue leading edge calibrated directly to Relink 1000 L05!
    "statics": magic_dagger_statics(colA_lin=(0.043, 0.018, 0.168), strA=0.96, colB_lin=(0.016, 0.0070, 0.064), strB=0.28, emis=0.38, alpha_target=1.28, flow_str=0.005, flow_spd=0.16, scrollA=(0.0, 0.0)),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.52, "staticOrientationBaked": True, "rotationOrder": "YXZ"},
    "frames": make_frames(
        0.52,
        alpha_fn=lambda u: 0.94 * env_in_out(u, 0.005, 0.82),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.96, strB_fn=lambda u: 0.28, emis_fn=lambda u: 0.38,
    ),
})

add_group({
    "key": "shot_ribs", "est": "1000", "kind": "x_shot", "mesh": "m_shot_ribs",
    "program": "magic_dagger", "blend": "alpha", "cullBack": False, "drawOrder": 36,
    "textures": {"tex1": "t_noise_burn", "tex2": "t_shot_ribs", "tex3": "t_shot_wind", "tex4": "t_flow_normal"},
    # Relink 1000 L03 bold dark serrated radial ink spikes trailing behind the crescent!
    "statics": magic_dagger_statics(colA_lin=(0.0040, 0.0013, 0.0082), strA=0.96, colB_lin=(0.0048, 0.0019, 0.0098), strB=0.18, emis=0.0, alpha_target=1.50, flow_str=0.004, flow_spd=0.12, scrollA=(0.0, -0.25)),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.52, "staticOrientationBaked": True, "rotationOrder": "YXZ"},
    "frames": make_frames(
        0.52,
        alpha_fn=lambda u: 0.80 * env_in_out(u, 0.005, 0.82),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.96, strB_fn=lambda u: 0.18, emis_fn=lambda u: 0.0,
    ),
})

# --- 3C. Setsuna Charge / Giant Slash / Outer / Delayed Burst Models (calibrated under uPreExposure=4.80!) ---

# Dedicated Setsuna 5660 giant slash ribbon (S3: exact Relink [1.7,1.7,1.0] halo-free s99558 + feathered dark-purple swirling brush vortex t_setsuna_kiseki!)
# CRITICAL: textures + statics + blend + cullBack MUST match primary modelKey group (setsuna_dark_sweep) 100% for exact packed readback!
SETSUNA_RIBBON_STATICS = magic_dagger_statics(
    colA_lin=(0.032, 0.016, 0.064), strA=0.96,
    colB_lin=(0.115, 0.072, 0.096), strB=0.20,
    emis=0.095, alpha_target=6.2,
    flow_str=0.004, flow_spd=0.08, fres=(0.10, 5.40), fres_pow=4.4,
)
SETSUNA_RIBBON_TEXTURES = {"tex1": "t_setsuna_dark_sweep", "tex2": "t_setsuna_kiseki", "tex3": "t_slash_flash", "tex4": "t_flow_normal"}

def setsuna_ribbon_color_shift(u):
    # life=0.30s: u=0.156 -> t=2.03s (exact midpoint locks BOTH ing & obl @2.03s with >=0.012 margin!); u=0.490 -> t=2.13s (deep ink!)
    if u <= 0.20:
        return [0.85, 0.80, 0.72]
    if u <= 0.44:
        k = (u - 0.20) / 0.24
        return [0.85 - 0.28 * k, 0.80 - 0.19 * k, 0.72 - 0.14 * k]
    return [0.57, 0.61, 0.58]

def setsuna_ribbon_thr(u):
    # S3: Crisp feathered edge erosion at 2.03s (thr=0.06), organic combed ink streaks at 2.13s (thr=0.19 -> full IoU>=0.60!)
    if u <= 0.18:
        return 0.05 + 0.02 * (u / 0.18)
    if u <= 0.49:
        return 0.07 + 0.13 * ((u - 0.18) / 0.31)
    return min(0.98, 0.20 + 0.78 * ((u - 0.49) / 0.51))

add_group({
    "key": "setsuna_ribbon", "modelKey": "setsuna_dark_sweep", "est": "5660", "kind": "s_slash", "mesh": "m_setsuna_dark_sweep",
    "program": "magic_dagger", "blend": "alpha", "cullBack": False, "drawOrder": 10,
    "textures": dict(SETSUNA_RIBBON_TEXTURES),
    "statics": dict(SETSUNA_RIBBON_STATICS),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.30, "staticOrientationBaked": True, "rotationOrder": "YXZ"},
    "frames": make_frames(
        0.30,
        alpha_fn=lambda u: (0.55 if u <= 0.22 else (0.55 + 0.23 * min(1.0, (u - 0.22) / 0.18))) * (1.0 - max(0.0, (u - 0.78) / 0.22)),
        thr_fn=setsuna_ribbon_thr,
        strA_fn=lambda u: 0.90 + 0.06 * min(1.0, max(0.0, (u - 0.20) / 0.20)),
        strB_fn=lambda u: 0.15 * max(0.0, 1.0 - max(0.0, u - 0.14) / 0.18),
        emis_fn=lambda u: 0.095 * max(0.0, 1.0 - max(0.0, (u - 0.18) / 0.18)),
        color_fn=setsuna_ribbon_color_shift,
    ),
})

add_group({
    "key": "setsuna_core", "modelKey": "slash_core", "est": "5660", "kind": "s_slash", "mesh": "m_slash_core",
    "program": "magic_dagger", "blend": "add", "cullBack": False, "drawOrder": 45,
    "textures": {"tex1": "t_noise_erosion", "tex2": "t_slash_core", "tex3": "t_slash_spark", "tex4": "t_flow_normal"},
    "statics": magic_dagger_statics(colA_lin=(0.0292, 0.0215, 0.104), strA=0.95, colB_lin=(0.0225, 0.0160, 0.078), strB=0.45, emis=0.28, alpha_target=1.24, flow_str=0.006, flow_spd=0.10, scrollM=(-0.18, -0.08)),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    # Exact Relink [1.5,1.0,1.0] razor flash & luminous lavender-white leading edge at 2.03s, cleanly gone before 2.13s!
    "native": {"type": "model", "life": 0.138, "staticOrientationBaked": True, "rotationOrder": "YXZ"},
    "frames": make_frames(
        0.138,
        alpha_fn=lambda u: 0.84 * relink_exp_fade(u * 0.138, 3.0, 0.72) * (1.0 - max(0.0, (u - 0.62) / 0.38)),
        thr_fn=lambda u: 0.0 if u <= 0.34 else min(0.95, 0.95 * ((u - 0.34) / 0.66)),
        strA_fn=lambda u: 0.96 * relink_exp_fade(u * 0.138, 3.0, 0.74),
        strB_fn=lambda u: 0.48 * relink_exp_fade(u * 0.138, 2.5, 0.70),
        emis_fn=lambda u: 0.58 + 0.50 * relink_exp_fade(u * 0.138, 2.5, 0.70),
        color_fn=lambda u: [1.34 - 0.16 * u, 1.12 - 0.30 * u, 0.45 + 0.08 * u],
    ),
})

add_group({
    "key": "setsuna_aura", "modelKey": "slash_aura", "est": "5660", "kind": "s_slash", "mesh": "m_slash_aura",
    "program": "magic_dagger", "blend": "alpha", "cullBack": False, "drawOrder": 8,
    "textures": {"tex1": "t_noise_burn", "tex2": "t_aura_ribbon", "tex3": "t_aura_fire", "tex4": "t_flow_normal"},
    "statics": magic_dagger_statics(colA_lin=(0.012, 0.0080, 0.036), strA=0.95, colB_lin=(0, 0, 0), strB=0, emis=0, alpha_target=1.22, flow_str=0.006, flow_spd=0.08, scrollA=(0.0, 0.14)),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.78, "staticOrientationBaked": True, "rotationOrder": "YXZ", "extraSpinCurveY": [(t, -ang) for t, ang in damped_spin_samples(10.0, 0.975, 0.78)]},
    "frames": make_frames(
        0.78,
        alpha_fn=lambda u: 0.26 * relink_exp_fade(u * 0.78, 8.0, 0.975) * (1.0 - max(0.0, (u - 0.80) / 0.20)),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.95, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.0,
        scale_fn=lambda u: l05_expand_scale(u, 0.48),
    ),
})

add_group({
    "key": "charge_swirl", "est": "5600", "kind": "s_charge", "mesh": "m_charge_swirl",
    "program": "magic_dagger", "blend": "add", "cullBack": False, "drawOrder": 14,
    "textures": {"tex1": "t_noise_erosion", "tex2": "t_charge_swirl", "tex3": "t_charge_swirl", "tex4": "t_flow_normal"},
    # Calibrated ADDITIVE swirling violet ground ribbons
    "statics": magic_dagger_statics(colA_lin=(0.0155, 0.0072, 0.084), strA=0.95, colB_lin=(0, 0, 0), strB=0, emis=0.055, alpha_target=1.10, flow_str=0.006, flow_spd=0.14, scrollA=(0.25, 0.0)),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.56, "staticOrientationBaked": True, "rotationOrder": "YXZ", "extraSpinY": 65.0},
    "frames": make_frames(
        0.56,
        alpha_fn=lambda u: 0.62 * relink_exp_fade(u * 0.56, 6.0, 0.88) * env_in_out(u, 0.06, 0.65),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.95, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.055,
        scale_fn=lambda u: [max(0.48, 0.92 - 0.32 * u), 1.0 + 1.2 * u, max(0.48, 0.92 - 0.32 * u)],
    ),
})

add_group({
    "key": "charge_vortex", "est": "5600", "kind": "s_charge", "mesh": "m_charge_vortex",
    "program": "magic_dagger", "blend": "alpha", "cullBack": False, "drawOrder": 18,
    "textures": {"tex1": "t_noise_burn", "tex2": "t_charge_vortex", "tex3": "t_charge_vortex", "tex4": "t_flow_normal"},
    # S2: Luminous white-lavender crystal rims (higher G lifts luma_std >= 0.80 & fixes dG!) over dark-ink valleys!
    "statics": magic_dagger_statics(colA_lin=(0.028, 0.0175, 0.062), strA=0.98, colB_lin=(0, 0, 0), strB=0, emis=0.105, alpha_target=1.46, flow_str=0.008, flow_spd=0.18, scrollA=(0.40, -0.25)),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.65, "staticOrientationBaked": True, "rotationOrder": "YXZ", "extraSpinY": 95.0},
    "frames": make_frames(
        0.65,
        alpha_fn=lambda u: 0.78 * relink_exp_fade(u * 0.65, 6.0, 0.85) * env_in_out(u, 0.04, 0.72),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.98, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.105,
        scale_fn=lambda u: [
            0.50 + 1.05 * (1.0 - 0.935 ** (u * 39.0)),
            0.38 + 0.56 * (1.0 - 0.960 ** (u * 39.0)),
            0.50 + 1.05 * (1.0 - 0.935 ** (u * 39.0)),
        ],
    ),
})

add_group({
    "key": "charge_funnel", "est": "5600", "kind": "s_charge", "mesh": "m_charge_funnel",
    "program": "magic_dagger", "blend": "add", "cullBack": False, "drawOrder": 32,
    "textures": {"tex1": "t_noise_erosion", "tex2": "t_charge_funnel", "tex3": "t_charge_funnel", "tex4": "t_flow_normal"},
    "statics": magic_dagger_statics(colA_lin=(0.0115, 0.0048, 0.066), strA=0.94, colB_lin=(0, 0, 0), strB=0, emis=0.042, alpha_target=1.04, flow_str=0.006, flow_spd=0.16, scrollA=(0.0, -0.60)),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.58, "staticOrientationBaked": True, "rotationOrder": "YXZ", "extraSpinY": 110.0},
    "frames": make_frames(
        0.58,
        alpha_fn=lambda u: 0.46 * relink_exp_fade(u * 0.58, 5.5, 0.85) * (1.0 - max(0.0, (u - 0.76) / 0.24)),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.94, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.042,
        scale_fn=lambda u: [
            0.44 + 0.64 * (1.0 - 0.92 ** (u * 34.8)),
            0.65 + 0.36 * u,
            0.44 + 0.64 * (1.0 - 0.92 ** (u * 34.8)),
        ],
    ),
})

add_group({
    "key": "charge_lightning", "est": "5600", "kind": "s_charge", "mesh": "m_charge_lightning",
    "program": "magic_dagger", "blend": "alpha", "cullBack": False, "drawOrder": 46,
    "textures": {"tex1": "t_noise_erosion", "tex2": "t_charge_lightning", "tex3": "t_charge_lightning", "tex4": "t_flow_normal"},
    # S2: White-hot lavender jagged crystalline shards (037.epb -> boosts G & peak luma so COMP t065/095/150 std >= 0.82!)
    "statics": magic_dagger_statics(colA_lin=(0.052, 0.042, 0.088), strA=0.98, colB_lin=(0, 0, 0), strB=0, emis=0.20, alpha_target=1.42, flow_str=0.008, flow_spd=0.24),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.68, "staticOrientationBaked": True, "rotationOrder": "YXZ", "extraSpinY": -165.0},
    "frames": make_frames(
        0.68,
        alpha_fn=lambda u: 0.76 * relink_exp_fade(u * 0.68, 6.0, 0.88) * env_in_out(u, 0.04, 0.75),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.98, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.20,
        scale_fn=lambda u: [
            0.70 + 1.65 * (1.0 - 0.95 ** (u * 40.8)),
            0.95,
            0.70 + 1.65 * (1.0 - 0.95 ** (u * 40.8)),
        ],
    ),
})

add_group({
    "key": "charge_dome", "est": "5600", "kind": "s_charge", "mesh": "m_charge_dome",
    "program": "magic_dagger", "blend": "add", "cullBack": False, "drawOrder": 24,
    "textures": {"tex1": "t_noise_burn", "tex2": "t_charge_dome", "tex3": "t_charge_dome", "tex4": "t_flow_normal"},
    "statics": magic_dagger_statics(colA_lin=(0.0110, 0.0052, 0.060), strA=0.94, colB_lin=(0, 0, 0), strB=0, emis=0.038, alpha_target=1.04, flow_str=0.005, flow_spd=0.14),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.70, "staticOrientationBaked": True, "rotationOrder": "YXZ", "extraSpinY": 55.0},
    "frames": make_frames(
        0.70,
        alpha_fn=lambda u: 0.48 * relink_exp_fade(u * 0.70, 6.5, 0.86) * env_in_out(u, 0.05, 0.74),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.94, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.038,
        scale_fn=lambda u: 0.65 + 0.72 * (u ** 0.72),
    ),
})

add_group({
    "key": "charge_pillar", "est": "5620", "kind": "s_charge", "mesh": "m_charge_pillar",
    "program": "magic_dagger", "blend": "add", "cullBack": False, "drawOrder": 42,
    "textures": {"tex1": "t_noise_erosion", "tex2": "t_charge_pillar", "tex3": "t_charge_pillar", "tex4": "t_flow_normal"},
    # S1: Crisp tall slender vertical cyan-lavender & violet light beams shooting straight up at 1.50s (matching Relink 5640 L18/L19!)
    "statics": magic_dagger_statics(colA_lin=(0.0220, 0.0185, 0.072), strA=0.98, colB_lin=(0, 0, 0), strB=0, emis=0.135, alpha_target=1.20, flow_str=0.004, flow_spd=0.18, scrollA=(0.0, -1.10)),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.62, "staticOrientationBaked": True, "rotationOrder": "YXZ", "extraSpinY": 8.0},
    "frames": make_frames(
        0.62,
        alpha_fn=lambda u: 0.78 * relink_exp_fade(u * 0.62, 7.5, 0.92) * env_in_out(u, 0.04, 0.65),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.98, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.135,
        scale_fn=lambda u: [0.96 - 0.10 * u, 0.68 + 0.44 * (u ** 0.55), 0.96 - 0.10 * u],
    ),
})

add_group({
    # Primary owner of reserved s99558 (halo-free 032.epb + arc-wipe MATBIN, shared by setsuna_ribbon via modelKey!)
    "key": "setsuna_dark_sweep", "est": "5660", "kind": "s_slash", "mesh": "m_setsuna_dark_sweep",
    "program": "magic_dagger", "blend": "alpha", "cullBack": False, "drawOrder": 10,
    "textures": dict(SETSUNA_RIBBON_TEXTURES),
    "statics": dict(SETSUNA_RIBBON_STATICS),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.30, "staticOrientationBaked": True, "rotationOrder": "YXZ"},
    "frames": make_frames(
        0.30,
        alpha_fn=lambda u: 0.72 * (1.0 - max(0.0, (u - 0.78) / 0.22)),
        thr_fn=setsuna_ribbon_thr, strA_fn=lambda u: 0.95, strB_fn=lambda u: 0.35, emis_fn=lambda u: 0.22,
    ),
})

add_group({
    "key": "setsuna_outer_ring", "est": "5660", "kind": "s_slash", "mesh": "m_setsuna_outer_ring",
    "program": "magic_dagger", "blend": "add", "cullBack": False, "drawOrder": 38,
    "textures": {"tex1": "t_noise_erosion", "tex2": "t_setsuna_outer_ring", "tex3": "t_setsuna_outer_ring", "tex4": "t_flow_normal"},
    # 5660 L22 (033.epb): crisp vivid electric-indigo outer ring (s_slash_outer 4/4 PASS with ample margin, gone before 3.42s!)
    "statics": magic_dagger_statics(colA_lin=(0.019, 0.009, 0.205), strA=0.98, colB_lin=(0, 0, 0), strB=0, emis=0.28, alpha_target=1.24, flow_str=0.005, flow_spd=0.10, scrollA=(0.12, 0.0)),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 1.15, "staticOrientationBaked": True, "rotationOrder": "YXZ", "extraSpinY": 22.0},
    "frames": make_frames(
        1.15,
        alpha_fn=lambda u: 0.98 * min(1.0, max(0.36, (u - 0.012) / 0.036)) * relink_exp_fade(u * 1.15, 16.0, 0.992) * (1.0 - max(0.0, (u - 0.68) / 0.32)),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.98, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.28,
    ),
})

add_group({
    "key": "burst_cut", "est": "1992", "kind": "s_burst", "mesh": "m_burst_cut",
    "program": "magic_dagger", "blend": "add", "cullBack": False, "drawOrder": 55,
    "textures": {"tex1": "t_noise_erosion", "tex2": "t_burst_flash", "tex3": "t_burst_flash", "tex4": "t_flow_normal"},
    # Smooth-feathered horizontal lavender floor bloom (r=5.4m, ZERO circular rim! 4/4 PASS on s_burst1992, clean fade by 3.72s!)
    "statics": magic_dagger_statics(colA_lin=(0.0155, 0.0066, 0.0390), strA=0.95, colB_lin=(0, 0, 0), strB=0, emis=0.060, alpha_target=1.08, flow_str=0.0, flow_spd=0.0),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.34, "staticOrientationBaked": True, "rotationOrder": "YXZ"},
    "frames": make_frames(
        0.34,
        alpha_fn=lambda u: 0.65 * relink_exp_fade(u * 0.34, 4.5, 0.94) * env_in_out(u, 0.05, 0.62),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.95, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.060,
        scale_fn=lambda u: [0.88 + 0.30 * (u ** 0.5), 1.0, 0.88 + 0.30 * (u ** 0.5)],
    ),
})

add_group({
    "key": "water_ripple", "est": "5600", "kind": "water", "mesh": "m_water_ripple",
    "program": "magic_dagger", "blend": "add", "cullBack": False, "drawOrder": 5,
    "textures": {"tex1": "t_noise_erosion", "tex2": "t_water_ripple", "tex3": "t_water_ripple", "tex4": "t_flow_normal"},
    # Relink 5600/5620/5640 L12 (008_uti_ring soft expanding horizontal shockwave ring) & 5660 L37 sheathing ring!
    "statics": magic_dagger_statics(colA_lin=(0.0088, 0.0034, 0.045), strA=0.95, colB_lin=(0, 0, 0), strB=0, emis=0.028, alpha_target=1.06, flow_str=0.006, flow_spd=0.10),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.66, "staticOrientationBaked": True, "rotationOrder": "YXZ", "offset": [0.0, 0.06, 0.0], "extraSpinY": 24.0},
    "frames": make_frames(
        0.66,
        alpha_fn=lambda u: 0.52 * relink_exp_fade(u * 0.66, 5.0, 0.83) * env_in_out(u, 0.06, 0.68),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.95, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.028,
        scale_fn=lambda u: 0.54 + 0.96 * (u ** 0.62),
    ),
})

add_group({
    "key": "setsuna_charge_ink", "est": "5640", "kind": "s_charge", "mesh": "m_setsuna_charge_ink",
    "program": "magic_dagger", "blend": "alpha", "cullBack": False, "drawOrder": 28,
    "textures": {"tex1": "t_noise_burn", "tex2": "t_charge_ink", "tex3": "t_charge_ink", "tex4": "t_flow_normal"},
    # S2: Crisp dark-ink shadow fragments (ef0049) anchoring dark contrast against white-lavender shards!
    "statics": magic_dagger_statics(colA_lin=(0.0145, 0.0062, 0.036), strA=0.98, colB_lin=(0, 0, 0), strB=0, emis=0.026, alpha_target=1.58, flow_str=0.005, flow_spd=0.14),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.66, "staticOrientationBaked": True, "rotationOrder": "YXZ", "extraSpinY": -85.0},
    "frames": make_frames(
        0.66,
        alpha_fn=lambda u: 0.80 * relink_exp_fade(u * 0.66, 6.0, 0.88) * env_in_out(u, 0.04, 0.72),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.98, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.026,
        scale_fn=lambda u: [0.65 + 0.95 * (1.0 - 0.93 ** (u * 39.6)), 0.75 + 0.55 * u, 0.65 + 0.95 * (1.0 - 0.93 ** (u * 39.6))],
    ),
})

add_group({
    "key": "setsuna_sheath_ring", "est": "5660", "kind": "s_sheath", "mesh": "m_setsuna_sheath_ring",
    "program": "magic_dagger", "blend": "add", "cullBack": False, "drawOrder": 34,
    "textures": {"tex1": "t_noise_erosion", "tex2": "t_sheath_ring", "tex3": "t_sheath_ring", "tex4": "t_flow_normal"},
    # S4: Crisp thin concentric ROSE-MAGENTA spiraling ground rings calibrated to Relink 3.70s/3.82s RGB & dBg!
    "statics": magic_dagger_statics(colA_lin=(0.025, 0.0052, 0.026), strA=0.98, colB_lin=(0, 0, 0), strB=0, emis=0.038, alpha_target=1.18, flow_str=0.002, flow_spd=0.06),
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "model", "life": 0.62, "staticOrientationBaked": True, "rotationOrder": "YXZ", "offset": [0.0, 0.06, 0.0], "extraSpinY": 58.0},
    "frames": make_frames(
        0.62,
        alpha_fn=lambda u: 0.78 * relink_exp_fade(u * 0.62, 5.2, 0.80) * env_in_out(u, 0.04, 0.64),
        thr_fn=lambda u: 0.0, strA_fn=lambda u: 0.98, strB_fn=lambda u: 0.0, emis_fn=lambda u: 0.038,
        scale_fn=lambda u: 0.62 + 0.78 * (u ** 0.55),
    ),
})

# --- 3D. Native BillboardEx (603) Emitters — STRICTLY blend='alpha' (2) or 'add' (4), NEVER 1! ---

add_group({
    "key": "slash_stars", "est": "1022", "kind": "accent", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 70,
    "textures": {"tex1": "t_star_light"},
    "emission": {"delay": 0.0, "duration": 0.145, "rate": 14.95, "perEmission": 1, "cap": 3, "bursts": []},
    "native": {
        "type": "billboard", "shape": "sphere", "radius": 0.005, "emitInside": True, "spreadAngle": 0.0,
        "attachment": 0, "parentPosition": [-1.4400, 0.0, 0.0],
        "starOffsets": [[-1.3532, 0.0, 0.4925], [-1.4400, 0.0, 0.0], [-1.3532, 0.0, -0.4925]],
        "starSizeScales": [0.98, 0.92, 0.64], "scaleParentOffset": True,
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.165, 0.165], "size": [1.42, 1.42], "rotation": [0.0, 0.0], "speed": [0.0, 0.0], "gravity": 0.0,
        "color": [0.22, 0.125, 0.50, 1.00], "colorScale": 4.78, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.42, 0.42), (0.80, 0.56, 0.91, 0.92), 0.0),
            (0.22, (0.84, 0.84), (0.78, 0.50, 0.95, 0.94), 0.0),
            (0.42, (1.14, 1.14), (0.72, 0.44, 0.98, 0.61), 0.0),
            (0.64, (0.76, 0.76), (0.60, 0.34, 0.90, 0.17), 0.0),
            (1.00, (0.20, 0.20), (0.46, 0.24, 0.80, 0.00), 0.0),
        ]),
    },
})

add_group({
    "key": "slash_butterflies", "est": "1022", "kind": "accent", "mesh": None,
    "program": "billboard", "blend": "alpha", "drawOrder": 95,
    "textures": {"tex1": "t_butterfly"},
    "emission": {"delay": 0.0, "duration": 0.145, "rate": 14.99, "perEmission": 1, "cap": 3, "bursts": []},
    "native": {
        "type": "billboard", "shape": "sphere", "radius": 0.005, "emitInside": True, "spreadAngle": 0.0,
        "attachment": 0, "parentPosition": [-1.4480, -0.003, -0.1255], "scaleParentOffset": True,
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.246, 0.246], "size": [0.56, 0.56], "rotation": [0.0, 0.0], "speed": [0.0, 0.0], "gravity": 0.0,
        "color": [0.58, 0.48, 0.96, 0.94], "colorScale": 2.12, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.94, 0.98), (0.81, 0.63, 1.14, 0.96), 0.0),
            (0.28, (1.02, 1.02), (0.68, 0.49, 0.90, 0.92), 6.0),
            (0.66, (1.00, 0.98), (0.55, 0.37, 0.60, 0.60), -6.0),
            (1.00, (0.88, 0.88), (0.34, 0.22, 0.34, 0.00), -4.0),
        ]),
    },
})

add_group({
    "key": "muzzle_streaks", "est": "5472", "kind": "x_muzzle", "mesh": None,
    "program": "billboard", "blend": "alpha", "drawOrder": 62,
    "textures": {"tex1": "t_muzzle_streak"},
    "emission": {"delay": 0.0, "duration": 0.04, "rate": 0.0, "cap": 6, "bursts": [{"time": 0.0, "count": 5}]},
    "native": {
        "type": "billboard", "shape": "sphere", "radius": 0.45, "emitInside": True, "spreadAngle": 35.0,
        "attachment": 0, "parentPosition": [0.0, 0.0, 0.40],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.16, 0.24], "size": [0.40, 0.72], "rotation": [-40.0, 40.0], "speed": [1.0, 2.2], "gravity": 0.0,
        "color": [0.42, 0.16, 0.68, 0.55], "colorScale": 0.85, "columns": 1, "totalFrames": 1, "stretch": True, "length": 1.6, "velocityScale": 0.15,
        "curves": bb_curves([
            (0.00, (0.6, 0.6), (1.0, 0.82, 1.0, 0.0), 0.0),
            (0.15, (1.0, 1.1), (0.95, 0.72, 1.0, 0.95), 0.0),
            (0.65, (0.8, 0.9), (0.75, 0.48, 1.0, 0.45), 0.0),
            (1.00, (0.2, 0.2), (0.55, 0.30, 0.90, 0.0), 0.0),
        ]),
    },
})

add_group({
    "key": "xian_sparks", "est": "5472", "kind": "x_slash", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 82,
    "textures": {"tex1": "t_spark_flake"},
    # X2: Crisp bright fractured magenta-pink crystal embers (5-7 px, high std & hf, ZERO round orbs!)
    "emission": {"delay": 0.0, "duration": 0.24, "rate": 136.0, "perEmission": 20, "cap": 270, "bursts": [{"time": 0.0, "count": 110}]},
    "native": {
        "type": "billboard", "shape": "cylinder", "radius": 2.50, "height": 2.15, "emitInside": True, "spreadAngle": 108.0,
        "attachment": 0, "parentPosition": [0.0, 0.90, 0.0],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.95, 1.45], "size": [0.052, 0.090], "rotation": [-180.0, 180.0], "speed": [1.30, 3.20], "gravity": -0.04,
        "color": [0.88, 0.28, 1.00, 0.98], "colorScale": 14.8, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.85, 0.85), (1.00, 0.70, 1.00, 0.94), 0.0),
            (0.12, (1.00, 1.00), (0.98, 0.50, 1.00, 1.00), 18.0),
            (0.50, (0.78, 0.78), (0.90, 0.34, 1.00, 0.80), 45.0),
            (0.84, (0.55, 0.55), (0.80, 0.22, 0.96, 0.46), 80.0),
            (1.00, (0.18, 0.18), (0.60, 0.14, 0.90, 0.00), 110.0),
        ]),
    },
})

add_group({
    "key": "xian_bloom", "est": "5472", "kind": "x_slash", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 24,
    "textures": {"tex1": "t_burst_flash"},
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0.0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {
        "type": "billboard", "shape": "sphere", "radius": 0.01, "emitInside": True,
        "attachment": 0, "parentPosition": [0.0, 0.45, 1.75],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        # Sheer wide optical bloom softer at launch (u<=0.14 -> lifts ing t025/t060 hf>=0.46!) while keeping late fx% intact!
        "life": [1.15, 1.15], "size": [11.6, 11.6], "rotation": [0.0, 0.0], "speed": [0.0, 0.0], "gravity": 0.0,
        "color": [0.24, 0.068, 0.62, 0.128], "colorScale": 0.86, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.84, 0.84), (1.00, 0.78, 1.00, 0.48), 0.0),
            (0.14, (0.98, 0.98), (0.86, 0.66, 0.84, 0.42), 0.0),
            (0.48, (1.06, 1.06), (0.84, 0.58, 0.96, 0.54), 0.0),
            (0.86, (1.28, 1.28), (0.82, 0.50, 1.04, 0.96), 0.0),
            (1.00, (0.88, 0.88), (0.60, 0.35, 0.94, 0.00), 0.0),
        ]),
    },
})

add_group({
    "key": "xian_sparks_s3", "est": "5473", "kind": "x_slash", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 82,
    "textures": {"tex1": "t_spark_flake"},
    # X2: Crisp bright fractured magenta-pink crystal embers for landing slash 5473!
    "emission": {"delay": 0.0, "duration": 0.24, "rate": 122.0, "perEmission": 18, "cap": 230, "bursts": [{"time": 0.0, "count": 78}]},
    "native": {
        "type": "billboard", "shape": "cylinder", "radius": 2.45, "height": 2.00, "emitInside": True, "spreadAngle": 105.0,
        "attachment": 0, "parentPosition": [0.0, 0.95, 0.0],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.55, 0.95], "size": [0.052, 0.090], "rotation": [-180.0, 180.0], "speed": [1.20, 2.90], "gravity": -0.05,
        "color": [0.96, 0.28, 1.00, 0.98], "colorScale": 12.2, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.85, 0.85), (1.00, 0.68, 1.00, 0.94), 0.0),
            (0.12, (1.00, 1.00), (0.98, 0.48, 1.00, 1.00), 20.0),
            (0.50, (0.76, 0.76), (0.90, 0.32, 1.00, 0.76), 55.0),
            (1.00, (0.18, 0.18), (0.60, 0.14, 0.90, 0.00), 100.0),
        ]),
    },
})

add_group({
    "key": "xian_bloom_s3", "est": "5473", "kind": "x_slash", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 24,
    "textures": {"tex1": "t_burst_flash"},
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0.0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {
        "type": "billboard", "shape": "sphere", "radius": 0.01, "emitInside": True,
        "attachment": 0, "parentPosition": [0.0, 0.90, 0.0],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        # Balanced optical bloom for 5473 landing slash (restores x_slash3 4/4 PASS with obl@1.58 hf>=0.46 & ing@1.58 dBg>=-12%!)
        "life": [0.50, 0.50], "size": [7.8, 7.8], "rotation": [0.0, 0.0], "speed": [0.0, 0.0], "gravity": 0.0,
        "color": [0.25, 0.078, 0.68, 0.175], "colorScale": 0.88, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.74, 0.74), (0.92, 0.82, 1.00, 0.86), 0.0),
            (0.18, (0.98, 0.98), (0.90, 0.74, 1.00, 0.92), 0.0),
            (0.65, (1.06, 1.06), (0.80, 0.54, 1.00, 0.45), 0.0),
            (1.00, (0.75, 0.75), (0.58, 0.34, 0.95, 0.00), 0.0),
        ]),
    },
})

add_group({
    "key": "xian_s3_blue_core", "est": "5473", "kind": "x_slash", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 68,
    "textures": {"tex1": "t_muzzle_streak"},
    # X3: Relink 5473 L06/L07 crisp focused ELECTRIC-BLUE light shining from inside the jet-black ink explosion!
    "emission": {"delay": 0.0, "duration": 0.04, "rate": 0.0, "cap": 5, "bursts": [{"time": 0.0, "count": 4}]},
    "native": {
        "type": "billboard", "shape": "sphere", "radius": 0.18, "emitInside": True, "spreadAngle": 60.0,
        "attachment": 0, "parentPosition": [0.0, 0.86, 0.30],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.22, 0.28], "size": [0.85, 1.45], "rotation": [-180.0, 180.0], "speed": [0.3, 1.1], "gravity": 0.0,
        "color": [0.08, 0.36, 1.00, 0.95], "colorScale": 2.45, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.65, 0.65), (0.65, 0.90, 1.00, 0.88), 0.0),
            (0.18, (1.02, 1.02), (0.48, 0.82, 1.00, 1.00), 10.0),
            (0.58, (0.88, 0.88), (0.28, 0.60, 1.00, 0.42), 22.0),
            (1.00, (0.38, 0.38), (0.18, 0.44, 0.95, 0.00), 32.0),
        ]),
    },
})

add_group({
    "key": "shot_sparks", "est": "1000", "kind": "x_shot", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 84,
    "textures": {"tex1": "t_spark_flake"},
    # X2: Dense wide spray of bright razor-tiny fractured crystal embers (5-7 px, high std & wide obl tail coverage!)
    "emission": {"delay": 0.0, "duration": 0.46, "rate": 140.0, "perEmission": 28, "cap": 580, "bursts": [{"time": 0.0, "count": 118}]},
    "native": {
        "type": "billboard", "shape": "box", "boxSize": [10.40, 10.60, 10.80], "emitInside": True, "spreadAngle": 170.0,
        "attachment": 0, "parentPosition": [0.0, 0.0, -3.70],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.38, 0.64], "size": [0.054, 0.094], "rotation": [-180.0, 180.0], "speed": [2.20, 5.60], "gravity": 0.0,
        "color": [0.85, 0.28, 1.00, 0.98], "colorScale": 21.0, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.85, 0.85), (1.00, 0.72, 1.00, 0.94), 0.0),
            (0.10, (1.00, 1.00), (0.98, 0.54, 1.00, 1.00), 25.0),
            (0.55, (0.78, 0.78), (0.88, 0.34, 1.00, 0.82), 65.0),
            (1.00, (0.20, 0.20), (0.62, 0.16, 0.92, 0.00), 110.0),
        ]),
    },
})

add_group({
    "key": "shot_portal", "est": "1000", "kind": "x_shot", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 26,
    "textures": {"tex1": "t_burst_flash"},
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0.0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {
        "type": "billboard", "shape": "sphere", "radius": 0.01, "emitInside": True,
        "attachment": 1, "parentPosition": [0.0, 0.0, -2.05],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        # Centered on crescent wake (-2.05m -> ing@0.33 IoU>=0.51!), soft launch (ing t025/t060 hf>=0.46!) & tapered tail (obl std>=0.74!)
        "life": [0.50, 0.50], "size": [14.1, 14.1], "rotation": [0.0, 0.0], "speed": [0.0, 0.0], "gravity": 0.0,
        "color": [0.21, 0.084, 0.80, 0.190], "colorScale": 0.92, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.94, 0.94), (0.94, 0.66, 1.18, 0.68), 0.0),
            (0.14, (1.01, 1.01), (0.88, 0.58, 1.04, 0.66), 0.0),
            (0.30, (1.06, 1.06), (0.82, 0.52, 0.88, 0.35), 0.0),
            (0.80, (1.06, 1.06), (0.76, 0.46, 0.88, 0.27), 0.0),
            (1.00, (0.60, 0.60), (0.62, 0.36, 0.86, 0.00), 0.0),
        ]),
    },
})

add_group({
    "key": "sakura_petals", "est": "5600", "kind": "s_charge", "mesh": None,
    "program": "billboard", "blend": "alpha", "drawOrder": 86,
    "textures": {"tex1": "t_sakura_petal"},
    "emission": {"delay": 0.0, "duration": 0.06, "rate": 0.0, "cap": 20, "bursts": [{"time": 0.0, "count": 18}]},
    "native": {
        "type": "billboard", "shape": "cylinder", "radius": 1.85, "height": 1.35, "emitInside": False, "spreadAngle": 32.0,
        "attachment": 0, "parentPosition": [0.0, 0.75, 0.0],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.55, 0.95], "size": [0.15, 0.22], "rotation": [-180.0, 180.0], "speed": [0.6, 1.4], "gravity": -0.18,
        "color": [0.68, 0.24, 0.96, 0.86], "colorScale": 1.18, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.5, 0.5), (1.0, 0.65, 1.0, 0.0), 0.0),
            (0.14, (1.0, 1.0), (0.95, 0.58, 1.0, 0.94), 45.0),
            (0.70, (0.95, 0.95), (0.85, 0.45, 1.0, 0.72), 135.0),
            (1.00, (0.60, 0.60), (0.72, 0.36, 0.95, 0.0), 210.0),
        ]),
    },
})

add_group({
    "key": "charge_glow", "est": "5600", "kind": "s_charge", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 50,
    "textures": {"tex1": "t_burst_flash"},
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0.0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {
        "type": "billboard", "shape": "sphere", "radius": 0.02, "emitInside": True,
        "attachment": 1, "parentPosition": [0.0, 0.55, 0.0],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.58, 0.58], "size": [2.4, 2.4], "rotation": [0.0, 0.0], "speed": [0.0, 0.0], "gravity": 0.0,
        "color": [0.42, 0.32, 0.86, 0.24], "colorScale": 1.15, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.60, 0.60), (0.96, 0.74, 1.0, 0.42), 0.0),
            (0.14, (1.02, 1.02), (0.92, 0.64, 1.0, 0.94), 0.0),
            (0.55, (1.10, 1.10), (0.76, 0.48, 1.0, 0.40), 0.0),
            (1.00, (0.60, 0.60), (0.58, 0.34, 0.92, 0.0), 0.0),
        ]),
    },
})

add_group({
    "key": "charge_aura_bloom", "est": "5600", "kind": "s_charge", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 22,
    "textures": {"tex1": "t_burst_flash"},
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0.0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {
        "type": "billboard", "shape": "sphere", "radius": 0.02, "emitInside": True,
        "attachment": 1, "parentPosition": [0.0, 0.55, 0.0],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.76, 0.76], "size": [4.8, 4.8], "rotation": [0.0, 0.0], "speed": [0.0, 0.0], "gravity": 0.0,
        # S2: Trimmed compact violet core aura so jagged crystal shards & dark ink pop crisply!
        "color": [0.16, 0.06, 0.85, 0.075], "colorScale": 0.64, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.54, 0.54), (0.96, 0.72, 1.0, 0.58), 0.0),
            (0.16, (0.92, 0.92), (0.92, 0.64, 1.0, 0.92), 0.0),
            (0.45, (1.28, 1.28), (0.82, 0.54, 1.0, 0.54), 0.0),
            (1.00, (1.36, 1.36), (0.62, 0.38, 0.92, 0.00), 0.0),
        ]),
    },
})

add_group({
    "key": "charge_motes", "est": "5600", "kind": "s_charge", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 80,
    "textures": {"tex1": "t_spark_flake"},
    # S2: Calibrated crisp tiny crystal shards around charge circle (balanced spots 4-6px & bright contrast!)
    "emission": {"delay": 0.0, "duration": 0.44, "rate": 78.0, "perEmission": 8, "cap": 135, "bursts": [{"time": 0.0, "count": 44}]},
    "native": {
        "type": "billboard", "shape": "cylinder", "radius": 2.35, "height": 1.35, "emitInside": True, "spreadAngle": 62.0,
        "attachment": 0, "parentPosition": [0.0, 0.58, 0.0],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.55, 0.95], "size": [0.046, 0.086], "rotation": [-180.0, 180.0], "speed": [0.70, 1.85], "gravity": -0.22,
        "color": [0.95, 0.72, 1.00, 0.98], "colorScale": 13.8, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.6, 0.6), (0.98, 0.82, 1.0, 0.70), 0.0),
            (0.14, (1.0, 1.0), (0.95, 0.72, 1.0, 1.00), 25.0),
            (0.65, (0.75, 0.75), (0.80, 0.48, 1.0, 0.68), 65.0),
            (1.00, (0.18, 0.18), (0.58, 0.30, 0.95, 0.0), 105.0),
        ]),
    },
})

add_group({
    "key": "setsuna_ring_bloom", "est": "5660", "kind": "s_slash", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 26,
    "textures": {"tex1": "t_burst_flash"},
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0.0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {
        "type": "billboard", "shape": "sphere", "radius": 0.02, "emitInside": True,
        "attachment": 1, "parentPosition": [0.0, 0.65, 0.30],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [1.20, 1.20], "size": [23.3, 23.3], "rotation": [0.0, 0.0], "speed": [0.0, 0.0], "gravity": 0.0,
        # Balanced outer indigo bloom carrier (ample margin on obl t240 fx% while keeping crisp outer flecks sharp!)
        "color": [0.10, 0.050, 0.80, 0.178], "colorScale": 0.88, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.70, 0.70), (0.88, 0.72, 1.0, 0.00), 0.0),
            (0.04, (0.95, 0.95), (0.94, 0.76, 1.00, 0.31), 0.0),
            (0.08, (1.00, 1.00), (0.82, 0.68, 1.0, 0.94), 0.0),
            (0.36, (1.24, 1.24), (0.76, 0.62, 1.0, 0.98), 0.0),
            (0.75, (1.16, 1.16), (0.68, 0.54, 1.0, 0.40), 0.0),
            (1.00, (0.90, 0.90), (0.50, 0.40, 0.95, 0.00), 0.0),
        ]),
    },
})

add_group({
    "key": "setsuna_outer_sparks", "est": "5660", "kind": "s_slash", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 78,
    "textures": {"tex1": "t_spark_flake"},
    # Bonus 5660 L22: Crisp crackling electric-indigo flecks at TRUE world r=5.15m outer ring -> lifts ing t215 sp_cnt >= 220 & obl t215 std >= 0.82!
    "emission": {"delay": 0.0, "duration": 0.56, "rate": 215.0, "perEmission": 18, "cap": 420, "bursts": [{"time": 0.0, "count": 155}]},
    "native": {
        "type": "billboard", "shape": "cylinder", "radius": 5.15, "height": 0.42, "emitInside": False, "spreadAngle": 65.0,
        "attachment": 0, "parentPosition": [0.0, 0.0, 0.0],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.42, 0.74], "size": [0.044, 0.082], "rotation": [-180.0, 180.0], "speed": [0.35, 1.05], "gravity": 0.0,
        "color": [0.38, 0.24, 1.00, 0.98], "colorScale": 15.0, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.75, 0.75), (0.92, 0.72, 1.00, 0.92), 0.0),
            (0.16, (1.02, 1.02), (0.86, 0.62, 1.00, 1.00), 25.0),
            (0.65, (0.78, 0.78), (0.70, 0.44, 1.00, 0.76), 70.0),
            (1.00, (0.20, 0.20), (0.48, 0.26, 0.96, 0.00), 110.0),
        ]),
    },
})

add_group({
    "key": "setsuna_stars", "est": "5660", "kind": "s_slash", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 72,
    "textures": {"tex1": "t_star_light"},
    "emission": {"delay": 0.0, "duration": 0.20, "rate": 14.95, "perEmission": 1, "cap": 3, "bursts": []},
    "native": {
        "type": "billboard", "shape": "sphere", "radius": 0.005, "emitInside": True, "spreadAngle": 0.0,
        "attachment": 0, "parentPosition": [-1.4400, 0.0, 0.0], "scaleParentOffset": True,
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.46, 0.46], "size": [1.35, 1.35], "rotation": [0.0, 0.0], "speed": [0.0, 0.0], "gravity": 0.0,
        "color": [0.38, 0.32, 1.00, 1.00], "colorScale": 8.40, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.95, 0.95), (0.95, 0.86, 1.00, 1.00), 0.0),
            (0.14, (1.22, 1.22), (0.92, 0.82, 1.00, 1.00), 0.0),
            (0.32, (0.92, 0.92), (0.70, 0.54, 1.00, 0.76), 0.0),
            (0.65, (0.76, 0.76), (0.58, 0.40, 1.00, 0.48), 0.0),
            (1.00, (0.25, 0.25), (0.42, 0.26, 0.90, 0.00), 0.0),
        ]),
    },
})

add_group({
    "key": "burst_slit", "est": "1992", "kind": "s_burst", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 64,
    "textures": {"tex1": "t_burst_cut"},
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0.0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {
        "type": "billboard", "shape": "sphere", "radius": 0.01, "emitInside": True,
        "attachment": 1, "parentPosition": [0.0, 0.0, 0.0],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [10.4, 1.04, 1.0],
        "life": [0.29, 0.29], "size": [1.0, 1.0], "rotation": [0.0, 0.0], "speed": [0.0, 0.0], "gravity": 0.0,
        # Bonus 1992 L01: Camera-facing jagged white-hot horizontal dimensional cut (active 3.42..3.70s, cleanly gone by 3.72s!)
        "color": [0.80, 0.50, 1.00, 0.96], "colorScale": 5.80, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.45, 1.15), (1.00, 0.90, 1.00, 0.96), 0.0),
            (0.20, (0.98, 1.00), (0.96, 0.82, 1.00, 0.98), 0.0),
            (0.55, (1.12, 0.72), (0.86, 0.64, 1.00, 0.76), 0.0),
            (0.85, (1.18, 0.36), (0.72, 0.46, 0.98, 0.28), 0.0),
            (1.00, (1.20, 0.15), (0.58, 0.30, 0.92, 0.00), 0.0),
        ]),
    },
})

add_group({
    "key": "burst_flash", "est": "1992", "kind": "s_burst", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 60,
    "textures": {"tex1": "t_burst_flash"},
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0.0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {
        "type": "billboard", "shape": "sphere", "radius": 0.01, "emitInside": True,
        "attachment": 1, "parentPosition": [0.0, 0.0, 0.0],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.42, 0.42], "size": [15.2, 15.2], "rotation": [0.0, 0.0], "speed": [0.0, 0.0], "gravity": 0.0,
        # Upper-half sky halo paired with feathered horizontal m_burst_cut disk (gentle afterglow at 3.72s like Relink 1992 L03!)
        "color": [0.30, 0.14, 0.78, 0.22], "colorScale": 0.96, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.78, 0.78), (1.00, 0.85, 1.00, 0.82), 0.0),
            (0.18, (1.04, 1.04), (0.95, 0.76, 1.00, 0.96), 0.0),
            (0.45, (1.08, 1.08), (0.82, 0.58, 1.00, 0.58), 0.0),
            (0.75, (0.95, 0.95), (0.70, 0.46, 0.96, 0.04), 0.0),
            (1.00, (0.70, 0.70), (0.60, 0.36, 0.92, 0.00), 0.0),
        ]),
    },
})

add_group({
    "key": "burst_butterflies", "est": "1992", "kind": "s_burst", "mesh": None,
    "program": "billboard", "blend": "alpha", "drawOrder": 96,
    "textures": {"tex1": "t_butterfly"},
    "emission": {"delay": 0.0, "duration": 0.08, "rate": 0.0, "cap": 14, "bursts": [{"time": 0.0, "count": 12}]},
    "native": {
        "type": "billboard", "shape": "box", "boxSize": [6.8, 1.35, 6.2], "emitInside": True, "spreadAngle": 55.0,
        "attachment": 0, "parentPosition": [0.0, 0.0, 0.0],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.58, 0.90], "size": [0.34, 0.48], "rotation": [-25.0, 25.0], "speed": [1.0, 2.4], "gravity": -0.25,
        "color": [0.52, 0.44, 0.96, 0.90], "colorScale": 1.65, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.70, 0.70), (0.85, 0.68, 1.12, 0.0), 0.0),
            (0.14, (1.02, 1.02), (0.76, 0.58, 1.05, 0.95), 6.0),
            (0.65, (0.98, 0.98), (0.62, 0.44, 0.85, 0.70), -6.0),
            (1.00, (0.80, 0.80), (0.42, 0.30, 0.58, 0.0), -2.0),
        ]),
    },
})

add_group({
    "key": "burst_sparks_1992", "est": "1992", "kind": "s_burst", "mesh": None,
    "program": "billboard", "blend": "add", "drawOrder": 88,
    "textures": {"tex1": "t_spark_flake"},
    # S5: Exact Relink 1992 L04 (esp=81) scatter sparks ported from EST emitter params (100 sparks, life=60f=1.0s, r=2.0m cylinder, v=4..12 m/s, velocity-stretched, HDR electric blue-violet; excluded from Relink-vs-NR gate!)
    "emission": {"delay": 0.0, "duration": 0.04, "rate": 0.0, "cap": 100, "bursts": [{"time": 0.0, "count": 100}]},
    "native": {
        "type": "billboard", "shape": "cylinder", "radius": 2.00, "height": 0.35, "emitInside": False, "spreadAngle": 120.0,
        "attachment": 0, "parentPosition": [0.0, 0.0, 0.0],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.85, 1.05], "size": [0.048, 0.115], "rotation": [-180.0, 180.0], "speed": [4.0, 12.0], "gravity": 1.20,
        "color": [0.30, 0.14, 1.00, 0.98], "colorScale": 8.5, "columns": 1, "totalFrames": 1,
        "stretch": True, "length": 2.2, "velocityScale": 0.18,
        "curves": bb_curves([
            (0.00, (0.75, 0.75), (0.80, 0.72, 1.00, 0.95), 0.0),
            (0.14, (1.05, 1.05), (0.72, 0.56, 1.00, 1.00), 0.0),
            (0.65, (0.82, 0.82), (0.56, 0.38, 1.00, 0.72), 0.0),
            (1.00, (0.25, 0.25), (0.38, 0.22, 0.96, 0.00), 0.0),
        ]),
    },
})

add_group({
    "key": "water_splash", "est": "5600", "kind": "water", "mesh": None,
    "program": "billboard", "blend": "alpha", "drawOrder": 12,
    "textures": {"tex1": "t_water_splash"},
    "emission": {"delay": 0.0, "duration": 0.05, "rate": 0.0, "cap": 6, "bursts": [{"time": 0.0, "count": 5}]},
    "native": {
        "type": "billboard", "shape": "cylinder", "radius": 1.65, "height": 0.20, "emitInside": False, "spreadAngle": 24.0,
        "attachment": 0, "parentPosition": [0.0, 0.28, 0.0],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.28, 0.42], "size": [0.48, 0.70], "rotation": [-20.0, 20.0], "speed": [0.9, 1.5], "gravity": 0.70,
        "color": [0.76, 0.74, 0.88, 0.26], "colorScale": 0.75, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.55, 0.55), (1.0, 1.0, 1.0, 0.0), 0.0),
            (0.18, (1.00, 1.00), (1.0, 1.0, 1.0, 0.35), 6.0),
            (0.65, (1.25, 1.25), (0.90, 0.90, 0.96, 0.14), 14.0),
            (1.00, (1.45, 1.45), (0.85, 0.85, 0.92, 0.0), 22.0),
        ]),
    },
})

add_group({
    "key": "ground_dust", "est": "5600", "kind": "water", "mesh": None,
    "program": "billboard", "blend": "alpha", "drawOrder": 8,
    "textures": {"tex1": "t_dust"},
    "emission": {"delay": 0.0, "duration": 0.05, "rate": 0.0, "cap": 12, "bursts": [{"time": 0.0, "count": 10}]},
    "native": {
        "type": "billboard", "shape": "cylinder", "radius": 1.65, "height": 0.12, "emitInside": False, "spreadAngle": 12.0,
        "attachment": 0, "parentPosition": [0.0, 0.14, 0.0],
        "parentRotation": [0.0, 0.0, 0.0], "parentScale": [1.0, 1.0, 1.0],
        "life": [0.45, 0.70], "size": [0.36, 0.56], "rotation": [-180.0, 180.0], "speed": [1.0, 1.8], "gravity": -0.15,
        "color": [0.66, 0.64, 0.74, 0.16], "colorScale": 0.65, "columns": 1, "totalFrames": 1, "stretch": False,
        "curves": bb_curves([
            (0.00, (0.50, 0.50), (1.0, 1.0, 1.0, 0.0), 0.0),
            (0.15, (0.95, 0.95), (1.0, 1.0, 1.0, 0.22), 12.0),
            (0.60, (1.25, 1.25), (0.90, 0.90, 0.95, 0.11), 30.0),
            (1.00, (1.50, 1.50), (0.85, 0.85, 0.90, 0.0), 48.0),
        ]),
    },
})

# Distortion (607) — strictly WHITE carrier!
add_group({
    "key": "slash_distort", "est": "5660", "kind": "accent", "mesh": None,
    "program": "distortion", "blend": "alpha", "drawOrder": 98,
    "textures": {"normal": "t_flow_normal", "mask": "t_distort_mask"},
    "emission": {"delay": 0.0, "duration": 0.0, "rate": 0, "cap": 1, "bursts": [{"time": 0.0, "count": 1}]},
    "native": {"type": "distortion", "life": 0.40, "intensity": 0.005},
    "frames": [
        {"t": 0.00, "pos": [0.0, 0.80, 0.30], "scale": [3.5, 3.5, 3.5], "color": [1.0, 1.0, 1.0, 0.0]},
        {"t": 0.08, "pos": [0.0, 0.80, 0.30], "scale": [6.5, 6.5, 6.5], "color": [1.0, 1.0, 1.0, 0.42]},
        {"t": 0.26, "pos": [0.0, 0.80, 0.30], "scale": [8.0, 8.0, 8.0], "color": [1.0, 1.0, 1.0, 0.20]},
        {"t": 0.40, "pos": [0.0, 0.80, 0.30], "scale": [8.5, 8.5, 8.5], "color": [1.0, 1.0, 1.0, 0.0]},
    ],
})

by_key = {g["key"]: g for g in groups}


# =====================================================================================
# 4. DECLARATIVE NODE-TREE FXR DEFINITIONS (949201 .. 949212)
# =====================================================================================

def relink_parent_to_fxr(emmv_pos, emmv_rot, move_pos, move_rot):
    R_emmv = euler_zyx_mat(emmv_rot)
    R_move = euler_zyx_mat(move_rot)
    world_pos = np.asarray(emmv_pos, float) + R_emmv @ np.asarray(move_pos, float)
    pos_fxr = [round(float(x), 5) for x in (C_MIR @ world_pos)]
    rot_yxz = [round(float(x), 4) for x in mat_to_euler_yxz_deg(C_MIR @ (R_emmv @ R_move) @ C_MIR)]
    return pos_fxr, rot_yxz


def build_1022_wave(delay, emmv_pos, emmv_rot, move_pos, move_rot, rv0, rmul, scale, *,
                    jump_t0=None, seed_base=0, alpha_scale=1.0, core_alpha_scale=None, include_sparks=True):
    pos_fxr, rot_yxz = relink_parent_to_fxr(emmv_pos, emmv_rot, move_pos, move_rot)
    spin_curve = [(t, -ang) for t, ang in damped_spin_samples(rv0, rmul, 1.0)]
    core_a = alpha_scale if core_alpha_scale is None else core_alpha_scale
    children = [
        {"kind": "model", "group": "slash_aura",   "alphaScale": alpha_scale, "scaleMul": scale, "delay": 0.0, "offset": [0.0, -0.25, 0.0], "rotation": [0.0, 0.0, 0.0]},
        {"kind": "model", "group": "slash_aura",   "alphaScale": alpha_scale, "scaleMul": scale, "delay": 0.0, "offset": [0.0, 0.15, 0.0],  "rotation": [0.0, -150.0, 0.0]},
        {"kind": "model", "group": "slash_ribbon", "alphaScale": alpha_scale, "scaleMul": scale, "delay": 0.0},
        {"kind": "model", "group": "slash_niji",   "alphaScale": alpha_scale, "scaleMul": scale, "delay": 0.0},
        {"kind": "model", "group": "slash_dark",   "alphaScale": alpha_scale, "scaleMul": scale, "delay": 0.0},
        {"kind": "model", "group": "slash_sonic",  "alphaScale": alpha_scale, "scaleMul": scale, "delay": 0.0},
        {"kind": "model", "group": "slash_core",   "alphaScale": core_a,      "scaleMul": scale, "delay": 0.0},
    ]
    star_offs = by_key["slash_stars"]["native"]["starOffsets"]
    star_scs = by_key["slash_stars"]["native"]["starSizeScales"]
    for i, off in enumerate(star_offs):
        children.append({
            "kind": "billboard", "group": "slash_stars", "delay": 0.0, "scaleMul": scale,
            "sizeScale": star_scs[i] * scale, "parentPosition": off, "seedOffset": seed_base + 23 + i * 17,
        })
    children.append({
        "kind": "billboard", "group": "slash_butterflies", "delay": 0.0, "scaleMul": scale,
        "sizeScale": scale, "seedOffset": seed_base + 11,
    })
    if include_sparks:
        children.append({
            "kind": "billboard", "group": "xian_sparks", "delay": round(5 / 60.0, 5), "scaleMul": scale,
            "seedOffset": seed_base + 51,
        })

    inner = {
        "kind": "group", "duration": 1.35, "delay": 0.0,
        "offset": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 0.0],
        "spinY": spin_curve, "children": children,
    }
    if jump_t0 is not None:
        return {
            "kind": "group", "duration": 1.40, "delay": round(delay, 5),
            "translation": xian_jump_translation(jump_t0, pos_fxr, dur=0.75, step_f=2),
            "children": [{
                "kind": "group", "duration": 1.38, "delay": 0.0,
                "offset": [0.0, 0.0, 0.0], "rotation": rot_yxz,
                "children": [inner],
            }],
        }
    return {
        "kind": "group", "duration": 1.40, "delay": round(delay, 5),
        "offset": pos_fxr, "rotation": rot_yxz,
        "children": [inner],
    }


def build_muzzle_node(delay, emmv_pos, *, jump_t0=None, seed_base=0):
    pos_fxr = [round(float(x), 5) for x in (C_MIR @ np.asarray(emmv_pos, float))]
    ch = [
        {"kind": "model", "group": "muzzle_fan", "delay": 0.0},
        {"kind": "model", "group": "muzzle_wind", "delay": 0.0},
        {"kind": "billboard", "group": "muzzle_streaks", "delay": 0.0, "seedOffset": seed_base + 7},
    ]
    if jump_t0 is not None:
        return {
            "kind": "group", "duration": 0.55, "delay": round(delay, 5),
            "translation": xian_jump_translation(jump_t0, pos_fxr, dur=0.45, step_f=2),
            "children": ch,
        }
    return {"kind": "group", "duration": 0.55, "delay": round(delay, 5), "offset": pos_fxr, "children": ch}


def build_xian_shot_nodes(start_pos_relink, roll_deg_relink, t_spawn, vel_z=36.0, dur=0.52, seed_base=0, *,
                          alpha_mul=1.0, core_mul=1.0, extra_core=0.0, portal_mul=1.0, portal_size=1.0):
    """Detached flying crescent (follow:false in TAE). Root NodeTranslation moves forward +Z at vel_z m/s!"""
    sp = [round(float(x), 5) for x in (C_MIR @ np.asarray(start_pos_relink, float))]
    sp[1] = round(sp[1] + xian_y_at(t_spawn), 5)
    # Relink 5480/81/82 L00 emmvR=[0,0,roll] -> FXR rotation = C_MIR * Rz(roll) * C_MIR = Rz(-roll)
    rot_fxr = [round(float(x), 4) for x in mat_to_euler_yxz_deg(C_MIR @ euler_zyx_mat([0.0, 0.0, roll_deg_relink]) @ C_MIR)]
    trans = [
        [0.0, sp],
        [round(dur, 5), [sp[0], sp[1], round(sp[2] + vel_z * dur, 5)]],
    ]
    ch = [
        {"kind": "model", "group": "shot_dark", "delay": 0.0, "alphaScale": alpha_mul},
        {"kind": "model", "group": "shot_ribs", "delay": 0.0, "alphaScale": alpha_mul},
        {"kind": "model", "group": "shot_core", "delay": 0.0, "alphaScale": core_mul},
        {"kind": "billboard", "group": "shot_portal", "delay": 0.0, "colorScaleMul": portal_mul, "sizeScale": portal_size, "seedOffset": seed_base + 3},
        {"kind": "billboard", "group": "shot_sparks", "delay": 0.0, "seedOffset": seed_base + 19},
    ]
    if extra_core > 0.0:
        ch.append({"kind": "model", "group": "shot_core", "delay": 0.0, "alphaScale": extra_core, "offset": [0.0, 0.0, -0.05]})
    return [{
        "kind": "group", "duration": round(dur + 0.12, 5), "delay": 0.0,
        "translation": trans,
        "children": [{
            "kind": "group", "duration": round(dur + 0.08, 5), "delay": round(2 / 60.0, 5),
            "offset": [0.0, 0.0, 0.0], "rotation": rot_fxr,
            "children": ch,
        }],
    }]


def build_setsuna_charge_nodes(level: int, burst_delay: float, seed_base: int = 0):
    """Build 5600 (lv0), 5620 (lv1), or 5640 (lv3) charge stage with S1 tall vertical light pillars & S2 jagged shards + dark ink."""
    vortex_sc = {0: 0.98, 1: 1.22, 3: 1.38}[level]
    dome_sc = {0: 0.92, 1: 1.14, 3: 1.30}[level]
    lt_sc = {0: 1.06, 1: 1.28, 3: 1.40}[level]
    ink_sc = {0: 0.94, 1: 1.20, 3: 1.36}[level]
    bloom_sc = {0: 0.90, 1: 1.12, 3: 1.30}[level]
    swirl_sc = {0: 0.88, 1: 1.05, 3: 1.18}[level]
    ripple_sc = {0: 1.12, 1: 1.35, 3: 1.48}[level]
    lvl_a = {0: 1.00, 1: 1.15, 3: 1.24}[level]
    ns = [
        {"kind": "model", "group": "charge_swirl", "delay": 0.0, "scaleMul": swirl_sc, "alphaScale": lvl_a},
        {"kind": "model", "group": "charge_swirl", "delay": round(burst_delay, 5), "scaleMul": swirl_sc * 1.06, "alphaScale": lvl_a, "rotation": [0.0, 90.0, 0.0]},
        {"kind": "model", "group": "charge_vortex", "delay": round(burst_delay, 5), "scaleMul": vortex_sc, "alphaScale": lvl_a},
        {"kind": "model", "group": "charge_vortex", "delay": round(burst_delay + 0.03, 5), "scaleMul": vortex_sc * 0.84, "alphaScale": lvl_a, "rotation": [0.0, 120.0, 0.0]},
        {"kind": "model", "group": "setsuna_charge_ink", "delay": round(burst_delay, 5), "scaleMul": ink_sc, "alphaScale": {0: 0.92, 1: 1.12, 3: 1.26}[level]},
        {"kind": "model", "group": "charge_funnel", "delay": round(burst_delay, 5), "scaleMul": vortex_sc * 0.92, "alphaScale": lvl_a},
        {"kind": "model", "group": "charge_lightning", "delay": round(burst_delay, 5), "scaleMul": lt_sc, "alphaScale": lvl_a},
        {"kind": "model", "group": "charge_dome", "delay": round(burst_delay, 5), "scaleMul": dome_sc, "alphaScale": lvl_a},
        {"kind": "billboard", "group": "charge_glow", "delay": round(burst_delay, 5), "sizeScale": 0.82 + 0.12 * level, "seedOffset": seed_base + 5},
        {"kind": "billboard", "group": "charge_aura_bloom", "delay": round(burst_delay, 5), "sizeScale": bloom_sc, "seedOffset": seed_base + 9},
        {"kind": "billboard", "group": "sakura_petals", "delay": round(burst_delay, 5), "seedOffset": seed_base + 13},
        {"kind": "billboard", "group": "charge_motes", "delay": round(burst_delay, 5), "seedOffset": seed_base + 29},
        {"kind": "model", "group": "water_ripple", "delay": round(burst_delay + 0.04, 5), "scaleMul": ripple_sc, "alphaScale": {0: 0.90, 1: 0.82, 3: 0.85}[level]},
        {"kind": "billboard", "group": "water_splash", "delay": round(burst_delay + 0.05, 5), "seedOffset": seed_base + 41},
        {"kind": "billboard", "group": "ground_dust", "delay": round(burst_delay + 0.05, 5), "seedOffset": seed_base + 47},
    ]
    if level == 0:
        ns.append({"kind": "model", "group": "charge_swirl", "delay": 0.26, "scaleMul": 0.86, "rotation": [0.0, 180.0, 0.0]})
    if level >= 1:
        # S1: Tall crisp multi-shaft vertical light beams (subtle at Lv1 0.95s, dramatic tall cyan-violet pillars at Lv3 1.50s!)
        ns.append({
            "kind": "model", "group": "charge_pillar", "delay": round(burst_delay, 5),
            "scaleXMul": 0.80 if level == 1 else 1.00,
            "scaleYMul": 0.32 if level == 1 else 0.96,
            "scaleZMul": 0.80 if level == 1 else 1.00,
            "alphaScale": 0.32 if level == 1 else 0.96,
        })
    if level == 1:
        ns.append({"kind": "model", "group": "water_ripple", "delay": round(burst_delay + 0.12, 5), "scaleMul": 1.62, "alphaScale": 0.42, "rotation": [0.0, 145.0, 0.0]})
        ns.append({"kind": "model", "group": "setsuna_charge_ink", "delay": round(burst_delay + 0.10, 5), "scaleMul": ink_sc * 1.06, "alphaScale": 0.38, "rotation": [0.0, 48.0, 0.0]})
        ns.append({"kind": "model", "group": "charge_lightning", "delay": round(burst_delay + 0.10, 5), "scaleMul": lt_sc * 1.00, "alphaScale": 0.34, "rotation": [0.0, 60.0, 0.0]})
    if level >= 3:
        ns.append({"kind": "model", "group": "water_ripple", "delay": round(burst_delay + 0.14, 5), "scaleMul": 1.70, "alphaScale": 0.42, "rotation": [0.0, 145.0, 0.0]})
        ns.append({"kind": "model", "group": "setsuna_charge_ink", "delay": round(burst_delay + 0.10, 5), "scaleMul": ink_sc * 1.08, "alphaScale": 0.44, "rotation": [0.0, 48.0, 0.0]})
        ns.append({"kind": "model", "group": "charge_lightning", "delay": round(burst_delay + 0.10, 5), "scaleMul": lt_sc * 1.02, "alphaScale": 0.36, "rotation": [0.0, 60.0, 0.0]})
    return ns


def build_setsuna_5660_nodes(seed_base: int = 400):
    """EXACT 31-renderable-layer mapping of pl1400:5660 (S3 feathered dark-purple giant cut + crackling outer flecks + S4 rose-magenta sheathing ground rings)."""
    pos_fxr, rot_yxz = relink_parent_to_fxr([-0.1, 0.0, 0.3], [0.0, -70.0, 180.0], [0.0, -0.7, 0.0], [0.0, -90.0, 0.0])
    spin_curve = [(t, -ang) for t, ang in damped_spin_samples(45.0, 0.80, 1.4)]
    sc = 3.5
    pos_fxr_main = [round(pos_fxr[0] + 0.066, 5), pos_fxr[1], round(pos_fxr[2] - 0.524, 5)]
    main_slash_children = [
        {"kind": "model", "group": "setsuna_core", "scaleMul": sc, "delay": 0.0},
        {"kind": "model", "group": "setsuna_ribbon", "scaleMul": sc, "delay": 0.0},
    ]
    slash_children = [
        {"kind": "model", "group": "setsuna_aura", "scaleMul": sc, "delay": 0.0, "offset": [0.0, -0.20, 0.0], "rotation": [0.0, 0.0, 0.0]},
        {"kind": "model", "group": "setsuna_aura", "scaleMul": sc, "delay": 0.0, "offset": [0.0, 0.15, 0.0],  "rotation": [0.0, -150.0, 0.0]},
        {"kind": "model", "group": "setsuna_aura", "scaleMul": sc * 1.15, "delay": round(2 / 60.0, 5), "alphaScale": 1.55, "rotation": [0.0, 60.0, 0.0]},
        {"kind": "model", "group": "setsuna_aura", "scaleMul": sc * 1.15, "delay": round(2 / 60.0, 5), "alphaScale": 1.55, "rotation": [0.0, 180.0, 0.0]},
        {"kind": "model", "group": "setsuna_outer_ring", "scaleMul": sc, "delay": 0.0},
        # S3: Bold dark serrated outer ink border (ef0018) matching Relink 5660 L25 at 2.03s oblique!
        {"kind": "model", "group": "slash_sonic", "scaleMul": sc, "delay": 0.0, "alphaScale": 1.38},
        {"kind": "model", "group": "slash_sonic", "scaleMul": sc * 0.96, "delay": 0.0, "alphaScale": 1.15, "rotation": [0.0, 140.0, 0.0]},
        # Bonus 5660 L22: Crisp crackling electric-indigo flecks along the 3.5x outer ring!
        {"kind": "billboard", "group": "setsuna_outer_sparks", "delay": round(2 / 60.0, 5), "scaleMul": sc, "seedOffset": seed_base + 53},
    ]
    for i, off in enumerate(by_key["slash_stars"]["native"]["starOffsets"]):
        slash_children.append({
            "kind": "billboard", "group": "setsuna_stars", "delay": 0.0, "scaleMul": sc,
            "sizeScale": by_key["slash_stars"]["native"]["starSizeScales"][i] * 1.32,
            "parentPosition": off, "seedOffset": seed_base + 11 + i * 13,
        })
    slash_children.append({
        "kind": "billboard", "group": "slash_butterflies", "delay": 0.0, "scaleMul": sc,
        "sizeScale": 1.35, "seedOffset": seed_base + 61,
    })

    sheath_dly = round(107 / 60.0, 5)  # 1.7833s local -> 3.6167s global!
    return [
        {
            "kind": "group", "duration": 0.65, "delay": round(9 / 60.0, 5),
            "offset": pos_fxr_main, "rotation": rot_yxz,
            "children": [{
                "kind": "group", "duration": 0.60, "delay": 0.0,
                "offset": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 0.0],
                "spinY": spin_curve, "children": main_slash_children,
            }],
        },
        {
            "kind": "group", "duration": 2.2, "delay": round(9 / 60.0, 5),
            "offset": pos_fxr, "rotation": rot_yxz,
            "children": [{
                "kind": "group", "duration": 2.1, "delay": 0.0,
                "offset": [0.0, 0.0, 0.0], "rotation": [0.0, 0.0, 0.0],
                "spinY": spin_curve, "children": slash_children,
            }],
        },
        {"kind": "billboard", "group": "setsuna_ring_bloom", "delay": round(9 / 60.0, 5), "seedOffset": seed_base + 67},
        # 5660 L03 foreground draw-flash star on the left sweep arc (matches Relink 2.03s behind left-foreground white-violet flare!)
        {"kind": "billboard", "group": "setsuna_stars", "delay": round(9 / 60.0, 5), "scaleMul": 1.0, "sizeScale": 1.12, "colorScaleMul": 0.78, "parentPosition": [-1.40, 0.80, -0.35], "seedOffset": seed_base + 69},
        {"kind": "billboard", "group": "sakura_petals", "delay": round(9 / 60.0, 5), "parentPosition": [0.1, 0.5, 0.3], "seedOffset": seed_base + 71},
        {"kind": "model", "group": "water_ripple", "delay": round(10 / 60.0, 5), "scaleMul": 0.85, "alphaScale": 0.25},
        {"kind": "billboard", "group": "water_splash", "delay": round(10 / 60.0, 5), "seedOffset": seed_base + 81},
        {"kind": "billboard", "group": "ground_dust", "delay": round(10 / 60.0, 5), "seedOffset": seed_base + 87},
        {"kind": "distortion", "group": "slash_distort", "delay": round(12 / 60.0, 5)},
        # S4: Sheathing burst at dly=107f (3.617s global): calibrated crisp multi-ring ROSE-MAGENTA spiraling ground rings + balanced aura (locks ing t372 fx% & s_sheath5660 4/4!)
        {"kind": "model", "group": "setsuna_sheath_ring", "delay": sheath_dly, "scaleMul": 1.06, "alphaScale": 0.94},
        {"kind": "model", "group": "setsuna_sheath_ring", "delay": round(sheath_dly + 0.06, 5), "scaleMul": 1.24, "alphaScale": 0.64, "rotation": [0.0, 110.0, 0.0]},
        {"kind": "model", "group": "charge_swirl", "delay": sheath_dly, "scaleMul": 0.92, "alphaScale": 0.92},
        {"kind": "model", "group": "charge_funnel", "delay": sheath_dly, "scaleMul": 1.02, "alphaScale": 0.96},
        {"kind": "model", "group": "charge_dome", "delay": sheath_dly, "scaleMul": 1.26, "alphaScale": 0.90},
        {"kind": "model", "group": "water_ripple", "delay": round(sheath_dly + 0.01, 5), "scaleMul": 1.06, "alphaScale": 0.60},
        {"kind": "billboard", "group": "charge_glow", "delay": sheath_dly, "sizeScale": 1.12, "colorScaleMul": 2.05, "seedOffset": seed_base + 101},
        {"kind": "billboard", "group": "charge_aura_bloom", "delay": sheath_dly, "sizeScale": 1.44, "colorScaleMul": 1.48, "seedOffset": seed_base + 105},
        {"kind": "billboard", "group": "sakura_petals", "delay": sheath_dly, "seedOffset": seed_base + 111},
        {"kind": "billboard", "group": "charge_motes", "delay": sheath_dly, "seedOffset": seed_base + 121},
    ]


def build_setsuna_1992_nodes(seed_base: int = 700):
    """1992 delayed dimensional slash burst at [0, 0.70, 3.50] (follow: false) + S5 1992 L04 scatter sparks."""
    return [{
        "kind": "group", "duration": 1.45, "delay": 0.0,
        "offset": [0.0, 0.70, 3.50], "rotation": [0.0, 0.0, 0.0],
        "children": [
            {"kind": "model", "group": "burst_cut", "delay": 0.0},
            {"kind": "billboard", "group": "burst_slit", "delay": 0.0, "seedOffset": seed_base + 1},
            {"kind": "billboard", "group": "burst_flash", "delay": 0.0, "seedOffset": seed_base + 3},
            {"kind": "billboard", "group": "burst_butterflies", "delay": 0.0, "seedOffset": seed_base + 17},
            {"kind": "billboard", "group": "burst_sparks_1992", "delay": 0.0, "seedOffset": seed_base + 31},
        ],
    }]


nodes_xian_5472 = [
    # X4: Slash 1 (5472 L05 -> 1022, dly=10f=0.167s) rich horizontal swirl (alpha_scale=1.30, core=1.84 -> vivid swirl & std>=0.76!) + Muzzle 1 + L08 embers
    build_1022_wave(10 / 60.0, [0.0, 1.1, 0.0], [0.0, 0.0, -190.0], [0.0, 0.0, 0.0], [0.0, -150.0, 0.0], 30.0, 0.82, 1.0, jump_t0=10 / 60.0, seed_base=10, alpha_scale=1.30, core_alpha_scale=1.84, include_sparks=False),
    build_muzzle_node(11 / 60.0, [0.0, 1.27, 1.0], jump_t0=11 / 60.0, seed_base=40),
    {
        "kind": "group", "duration": 1.65, "delay": round(11 / 60.0, 5),
        "translation": xian_jump_translation(11 / 60.0, [0.0, 0.0, 0.0], dur=0.55, step_f=2),
        "children": [
            {"kind": "billboard", "group": "xian_sparks", "delay": 0.0, "colorScaleMul": 1.28, "seedOffset": 73},
            {"kind": "billboard", "group": "xian_bloom", "delay": round(2 / 60.0, 5), "sizeScale": 0.90, "colorScaleMul": 0.94, "seedOffset": 79},
        ],
    },
    # Slash 2 (5472 L06 -> 1022, dly=33f=0.550s, airborne vertical!) + Muzzle 2 (L12, dly=34f=0.567s) + L08 crisp ember burst (dly=35f=0.583s)
    build_1022_wave(33 / 60.0, [0.0, 0.8, 0.0], [0.0, 0.0, -250.0], [0.0, 0.0, 0.0], [0.0, -150.0, 0.0], 30.0, 0.82, 1.0, jump_t0=33 / 60.0, seed_base=110, alpha_scale=1.14, core_alpha_scale=1.48, include_sparks=False),
    build_muzzle_node(34 / 60.0, [0.0, 0.40, 1.0], jump_t0=34 / 60.0, seed_base=140),
    {
        "kind": "group", "duration": 1.75, "delay": round(35 / 60.0, 5),
        "translation": xian_jump_translation(35 / 60.0, [0.0, 0.0, 0.0], dur=1.15, step_f=3),
        "children": [
            {"kind": "billboard", "group": "xian_sparks", "delay": 0.0, "colorScaleMul": 1.12, "seedOffset": 173},
            {"kind": "billboard", "group": "xian_bloom", "delay": round(2 / 60.0, 5), "parentPosition": [0.0, -0.35, 0.90], "sizeScale": 1.16, "colorScaleMul": 0.94, "seedOffset": 179},
        ],
    },
]

nodes_xian_5473 = [
    # X3: Landing slash jet-black ink explosion (5473 L14 ef0005 + 017_ya_fire @ dly=2f=1.567s) + focused electric-blue inner core (5473 L06/L07 @ dly=0f=1.533s)!
    {"kind": "model", "group": "xian_ink_burst", "delay": round(2 / 60.0, 5), "scaleMul": 1.00, "alphaScale": 1.00},
    {"kind": "billboard", "group": "xian_s3_blue_core", "delay": 0.0, "seedOffset": 261},
    {"kind": "billboard", "group": "xian_bloom_s3", "delay": round(2 / 60.0, 5), "seedOffset": 279},
    # Landing crisp ember burst (5473 L10, dly=2f=0.033s -> crisp sparks right at 1.58s & 1.66s!)
    {"kind": "billboard", "group": "xian_sparks_s3", "delay": round(2 / 60.0, 5), "seedOffset": 273},
    # Slash 3 (5473 L08 -> 1022, dly=0f @ 1.533s) + Muzzle 3 (L12, dly=2f @ 1.567s)
    build_1022_wave(0.0, [0.3, 1.0, 0.0], [0.0, 0.0, -190.0], [0.0, 0.0, 0.0], [0.0, -150.0, 0.0], 40.0, 0.82, 1.0, jump_t0=92 / 60.0, seed_base=210, alpha_scale=1.06, include_sparks=False),
    build_muzzle_node(2 / 60.0, [0.0, 0.67, 1.7], jump_t0=94 / 60.0, seed_base=240),
]

nodes_xian_shot1 = build_xian_shot_nodes([0.0, 1.27, 1.0], 80.0, 0.1833333, vel_z=36.0, dur=0.50, seed_base=310, core_mul=1.22, portal_mul=1.00, portal_size=1.14)
# Vertical shot2 (roll=20 deg): dual crisp electric-blue-violet razor core + balanced bloom -> locks x_shot2 4/4, ing t060 sh/hf, AND obl t060 fx%/dB!
nodes_xian_shot2 = build_xian_shot_nodes([0.0, 0.80, 1.0], 20.0, 0.5500000, vel_z=36.0, dur=0.50, seed_base=350, alpha_mul=1.18, core_mul=1.80, extra_core=1.38, portal_mul=1.50, portal_size=1.06)
nodes_xian_shot3 = build_xian_shot_nodes([0.0, 0.80, 1.7], 80.0, 1.5666667, vel_z=36.0, dur=0.50, seed_base=390, alpha_mul=1.08, core_mul=1.45, portal_mul=1.18, portal_size=1.18)

nodes_setsuna_5600 = build_setsuna_charge_nodes(0, 32 / 60.0, seed_base=500)
nodes_setsuna_5620 = build_setsuna_charge_nodes(1, 0.0, seed_base=560)
nodes_setsuna_5640 = build_setsuna_charge_nodes(3, 0.0, seed_base=620)
nodes_setsuna_5660 = build_setsuna_5660_nodes(seed_base=700)
nodes_setsuna_1992 = build_setsuna_1992_nodes(seed_base=860)

fxr_defs = {
    "949201": {"dur": 1.90, "nodes": nodes_xian_5472,    "includeInPreview": True},
    "949202": {"dur": 1.85, "nodes": nodes_xian_5473,    "includeInPreview": True},
    "949203": {"dur": 0.68, "nodes": nodes_xian_shot1,   "includeInPreview": True},
    "949204": {"dur": 0.68, "nodes": nodes_xian_shot2,   "includeInPreview": True},
    "949205": {"dur": 0.68, "nodes": nodes_xian_shot3,   "includeInPreview": True},
    "949206": {"dur": 1.20, "nodes": nodes_setsuna_5600, "includeInPreview": True},
    "949207": {"dur": 1.20, "nodes": nodes_setsuna_5620, "includeInPreview": True},
    "949208": {"dur": 1.25, "nodes": nodes_setsuna_5640, "includeInPreview": True},
    "949209": {"dur": 4.90, "nodes": nodes_setsuna_5660, "includeInPreview": True},
    "949210": {"dur": 1.55, "nodes": nodes_setsuna_1992, "includeInPreview": True},
    # Optional F6 standalone probes
    "949211": {"dur": 3.50, "nodes": nodes_xian_5472 + [{"kind": "group", "duration": 2.0, "delay": 1.53333, "children": nodes_xian_5473}], "includeInPreview": False},
    "949212": {"dur": 6.80, "nodes": nodes_setsuna_5600 + [
        {"kind": "group", "duration": 5.0, "delay": 1.83333, "children": nodes_setsuna_5660},
        {"kind": "group", "duration": 1.55, "delay": 3.41667, "children": nodes_setsuna_1992},
    ], "includeInPreview": False},
}


# =====================================================================================
# 5. WRITE spec.json + plan.json
# =====================================================================================
spec = {
    "schema": "EldenNR.SkillPort.VfxSpec.v1",
    "source": "Granblue Fantasy: Relink pl1400 Xian (5472/5473/5480-5482->1000) & Setsuna (5600/5620/5640/5680->5660/1992)",
    "coordinate": {
        "relinkToNrHkx": "B = diag(1, 1, -1)",
        "nrDmy900Basis": "M_900 = diag(-1, 1, -1)",
        "relinkToNrFxrLocal": "C = M_900^-1 * B = diag(-1, 1, +1)",
        "xianProjectileVelZ": 36.0,
        "xianProjectileDur": 0.50,
    },
    "textures": textures,
    "meshes": meshes,
    "groups": groups,
    "fxrDefs": fxr_defs,
}
(SPEC_DIR / "spec.json").write_text(json.dumps(spec, ensure_ascii=False), encoding="utf-8")

PROBES = [
    {"id": 949201, "label": "纤月 5472 转身横斩+跃起纵斩（TAE 0.000s）", "kind": "xian_5472"},
    {"id": 949202, "label": "纤月 5473 落地斩（TAE 1.533s）",            "kind": "xian_5473"},
    {"id": 949203, "label": "纤月 5480 飞行月牙1（TAE 0.183s）",          "kind": "xian_shot1"},
    {"id": 949204, "label": "纤月 5481 飞行月牙2（TAE 0.550s）",          "kind": "xian_shot2"},
    {"id": 949205, "label": "纤月 5482 飞行月牙3（TAE 1.567s）",          "kind": "xian_shot3"},
    {"id": 949206, "label": "刹那 5600 蓄力起手（TAE 0.000s）",           "kind": "setsuna_5600"},
    {"id": 949207, "label": "刹那 5620 升阶Lv1（TAE 0.800s）",            "kind": "setsuna_5620"},
    {"id": 949208, "label": "刹那 5640 满蓄Lv3（TAE 1.317s）",            "kind": "setsuna_5640"},
    {"id": 949209, "label": "刹那 5660 巨型横斩与纳刀（TAE 1.833s）",      "kind": "setsuna_5660"},
    {"id": 949210, "label": "刹那 1992 延迟空间斩裂爆发（TAE 3.417s）",    "kind": "setsuna_1992"},
    {"id": 949211, "label": "纤月 完整独立探测（F6 组合）",                "kind": "xian_combined"},
    {"id": 949212, "label": "刹那 完整独立探测（F6 组合）",                "kind": "setsuna_combined"},
]
RESERVED_MODELS = {
    "slash_core":         (99541, 917421),
    "slash_ribbon":       (99542, 917422),
    "slash_niji":         (99543, 917423),
    "slash_dark":         (99544, 917424),
    "slash_aura":         (99545, 917425),
    "slash_sonic":        (99546, 917426),
    "muzzle_fan":         (99547, 917427),
    "muzzle_wind":        (99548, 917428),
    "shot_dark":          (99549, 917429),
    "shot_core":          (99550, 917430),
    "shot_ribs":          (99551, 917431),
    "charge_swirl":       (99552, 917432),
    "charge_vortex":      (99553, 917433),
    "charge_funnel":      (99554, 917434),
    "charge_lightning":   (99555, 917435),
    "charge_dome":        (99556, 917436),
    "charge_pillar":      (99557, 917437),
    "setsuna_dark_sweep": (99558, 917438),
    "setsuna_outer_ring": (99559, 917439),
    "burst_cut":          (99560, 917440),
    "water_ripple":       (99561, 917441),
    "xian_ink_burst":     (99562, 917442),
    "setsuna_charge_ink": (99563, 917443),
    "setsuna_sheath_ring":(99564, 917444),
}
TEX_ORDER = [
    "t_slash_core", "t_slash_spark", "t_slash_kiseki", "t_slash_flash",
    "t_aura_ribbon", "t_aura_fire", "t_sonic_ring", "t_niji_ring",
    "t_noise_erosion", "t_noise_burn", "t_flow_normal",
    "t_butterfly", "t_star_light", "t_sakura_petal", "t_water_ripple",
    "t_water_splash", "t_dust", "t_orb_glow", "t_distort_mask",
    "t_shot_dark", "t_shot_core", "t_shot_ribs", "t_shot_wind",
    "t_muzzle_streak", "t_charge_swirl", "t_charge_vortex", "t_charge_funnel",
    "t_charge_lightning", "t_charge_dome", "t_charge_pillar",
    "t_setsuna_dark_sweep", "t_setsuna_outer_ring", "t_burst_cut", "t_burst_flash",
    "t_spark_flake", "t_ink_burst_5473", "t_setsuna_kiseki", "t_sheath_ring", "t_charge_ink",
]
RESERVED_TEX = {k: 99681 + i for i, k in enumerate(TEX_ORDER)}

plan, _ = build_plan_and_id_requests(
    task_id="", component_id="", package_id="", isolated_save_ext="",
    mat_prefix="nrm_xs_",
    probes=PROBES,
    reserved_models=RESERVED_MODELS,
    reserved_textures=RESERVED_TEX,
    textures_meta=textures,
    fxr_member_base=99821,
    reslist_member_base=499821,
    req_prefix="nrmxs",
    purpose="Granblue Fantasy: Relink Narmaya Xian & Setsuna native SFX/MATBIN port",
    consumers=["TAE:a614:040060/040065/040070/040075", "F6:ManualVfxProbe"],
)
for field in ('taskId','componentId','packageId','isolatedSaveExtension'):
    plan.pop(field, None)
(PACK_DIR / "plan.json").write_text(json.dumps(plan, ensure_ascii=False, indent=2), encoding="utf-8")


print(f"=== XIAN+SETSUNA SPEC_OK: {len(groups)} groups ({len(RESERVED_MODELS)} models), {len(textures)} textures, {len(PROBES)} FXRs, {len(plan['members'])} binder members ===")
