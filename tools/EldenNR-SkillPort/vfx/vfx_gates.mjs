/** Stage 5: Generalized Detail Acceptance Gate Runner across 1..N moves.
 *  Checks:
 *    0. Zero-FX background parity (left vs right mean RGB within ±0.03 per channel on every view)
 *    1. Per-unit shape IoU (>= 0.50, 8 px disk dilation @ 800 px width), mean FX RGB (|dRGB| <= 0.05), translucency dBg (|rel| <= 20%)
 *    2. Composite fx% within ±25% of source (and mean FX RGB within ±0.05 on gated frames)
 *    3. General Visual Detail Gates (calibrated on Kyoka v9 gold baseline):
 *       - D1 Edge Sharpness ratio (mean|grad(I-BG)|/mean|I-BG|): >= 0.56 (units & comp)
 *       - D2 High-Freq Laplacian detail ratio (mean|lap(I-BG)|/mean|I-BG|): >= 0.445 (units & comp)
 *       - D3 Internal Luminance Contrast std ratio (>= 0.55 units / >= 0.72 comp) + Dark-Ink preservation
 *       - D4 Bright Spark/Detail Spot Size & Density on comp (spot_med <= 2.25x, spot_cnt >= 0.25x)
 *    4. Optional coordinate-axes alignment sheet (--axes)
 *  Generates per-move layer compare sheet, composite behind/oblique sheets, and metrics JSON. */
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { openPreview } from './vfx_preview_host.mjs';

function getArg(flag, fallback = null) {
  const idx = process.argv.indexOf(flag);
  if (idx >= 0 && idx + 1 < process.argv.length) return process.argv[idx + 1];
  const pref = process.argv.find(a => a.startsWith(flag + '='));
  return pref ? pref.slice(flag.length + 1) : fallback;
}

const W = path.resolve(getArg('--work') || '.');
const planArg = getArg('--plan', 'v1');
const modeArg = getArg('--mode', 'realgame');
const outSub = getArg('--out', 'r8-gates');
const onlyMove = getArg('--move', null);
const composeOnly = process.argv.includes('--compose-only');
const strictExit = process.argv.includes('--strict');
const captureAxes = process.argv.includes('--axes');

const cfg = JSON.parse(fs.readFileSync(path.join(W, 'vfx.json'), 'utf8').replace(/^\uFEFF/, ''));
const targetMoves = onlyMove ? cfg.moves.filter(m => m.id === onlyMove) : cfg.moves;
if (!targetMoves.length) throw Error('No matching move for --move=' + onlyMove);

const rawRoot = path.join(W, 'analysis', outSub);
fs.mkdirSync(rawRoot, { recursive: true });

if (!composeOnly) {
  const { browser, page, errors } = await openPreview(W, `plan=${planArg}&view=ingame&time=0.0&mode=${modeArg}`, 1602, 744);
  try {
    for (const mv of targetMoves) {
      const gates = mv.gates;
      if (!gates) continue;
      const mRaw = path.join(rawRoot, mv.id);
      fs.mkdirSync(mRaw, { recursive: true });

      await page.evaluate(id => window.__setMove(id), mv.id);
      const views = gates.views || ['ingame', 'oblique'];
      const units = gates.units || [];
      const fullFrames = gates.fullFrames || [];

      // Collect all unique timestamps needed for bg capture per view (sorted strictly ascending!)
      const bgTimesSet = new Map();
      if (gates.bgTime !== undefined) bgTimesSet.set('bg', Number(gates.bgTime));
      for (const u of units) {
        const ts = u.times || gates.isoTimes || [];
        for (const tm of ts) bgTimesSet.set(tm.tag, Number(tm.t));
      }
      for (const ff of fullFrames) {
        bgTimesSet.set('full_' + ff.tag, Number(ff.t));
      }

      // Group unit captures by timestamp so simulation seeks strictly forward per view!
      for (const vw of views) {
        // 1. Capture bg + isolated units in strictly ascending time order
        const unitEventsByTime = new Map();
        for (const u of units) {
          const uViews = u.views || views;
          if (!uViews.includes(vw)) continue;
          const ts = u.times || gates.isoTimes || [];
          for (const tm of ts) {
            const key = `${Number(tm.t).toFixed(5)}|${tm.tag}`;
            if (!unitEventsByTime.has(key)) unitEventsByTime.set(key, { t: Number(tm.t), tag: tm.tag, units: [] });
            unitEventsByTime.get(key).units.push(u);
          }
        }
        const sortedIso = [...unitEventsByTime.values()].sort((a, b) => a.t - b.t);
        for (const entry of sortedIso) {
          await page.evaluate(([t, v]) => window.__renderIsolated(t, v, [], []), [entry.t, vw]);
          await page.locator('#left').screenshot({ path: path.join(mRaw, `bg_${vw}_src_${entry.tag}.png`) });
          await page.locator('#right').screenshot({ path: path.join(mRaw, `bg_${vw}_nr_${entry.tag}.png`) });
          for (const u of entry.units) {
            await page.evaluate(([t, v, l, r]) => window.__renderIsolated(t, v, l, r), [entry.t, vw, u.l, u.r]);
            await page.locator('#left').screenshot({ path: path.join(mRaw, `iso_${vw}_src_${u.tag}_${entry.tag}.png`) });
            await page.locator('#right').screenshot({ path: path.join(mRaw, `iso_${vw}_nr_${u.tag}_${entry.tag}.png`) });
          }
        }

        // 2. Capture full composite frames + zero-FX bg at each composite timestamp (ascending!)
        const sortedFull = [...fullFrames].sort((a, b) => a.t - b.t);
        const excludeR = Array.isArray(gates.excludeRightGroups) && gates.excludeRightGroups.length ? gates.excludeRightGroups : null;
        for (const ff of sortedFull) {
          await page.evaluate(([t, v]) => window.__renderIsolated(t, v, [], []), [ff.t, vw]);
          await page.locator('#left').screenshot({ path: path.join(mRaw, `bgfull_${vw}_src_${ff.tag}.png`) });
          await page.locator('#right').screenshot({ path: path.join(mRaw, `bgfull_${vw}_nr_${ff.tag}.png`) });

          if (excludeR) {
            await page.evaluate(([t, v, ex]) => window.__renderIsolated(t, v, null, null, ex), [ff.t, vw, excludeR]);
          } else {
            await page.evaluate(([t, v]) => window.__render(t, v), [ff.t, vw]);
          }
          await page.locator('#left').screenshot({ path: path.join(mRaw, `full_${vw}_src_${ff.tag}.png`) });
          await page.locator('#right').screenshot({ path: path.join(mRaw, `full_${vw}_nr_${ff.tag}.png`) });
        }

        // 3. Optional axes alignment capture
        if (captureAxes && Array.isArray(gates.axesFrames)) {
          await page.evaluate(() => window.__setAxes(true));
          for (const af of [...gates.axesFrames].sort((a, b) => a.t - b.t)) {
            await page.evaluate(([t, v]) => window.__render(t, v), [af.t, vw]);
            await page.locator('#left').screenshot({ path: path.join(mRaw, `axes_${vw}_src_${af.tag}.png`) });
            await page.locator('#right').screenshot({ path: path.join(mRaw, `axes_${vw}_nr_${af.tag}.png`) });
          }
          await page.evaluate(() => window.__setAxes(false));
        }
      }

      const st = await page.evaluate(() => window.__stats());
      console.log(`GATES_CAPTURE_OK [${mv.id}]:`, JSON.stringify(st), 'errors=', errors.length);
      if (errors.length) throw Error('Preview errors: ' + errors.join('; '));
      if (st.glErrors.some(x => x !== 0)) throw Error('GL errors: ' + JSON.stringify(st.glErrors));
    }
  } finally {
    await browser.close();
  }
}

// Compute all quantitative gates & compose annotated comparison sheets in Python (Pillow + NumPy)
const pyScript = `
import json, sys, numpy as np
from collections import deque
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

W = Path(sys.argv[1])
raw_root = Path(sys.argv[2])
plan_arg = sys.argv[3]
only_move = sys.argv[4] or None
strict_exit = sys.argv[5] == '1'
do_axes = sys.argv[6] == '1'
out_sub = sys.argv[7]

cfg = json.loads((W / 'vfx.json').read_text(encoding='utf-8-sig'))
out_dir = W / 'analysis'
moves = [m for m in cfg['moves'] if not only_move or m['id'] == only_move]

def load_rgb(p):
    return np.asarray(Image.open(p).convert('RGB'), dtype=np.float32) / 255.0

def dilate_mask_px(mask_bool, r_px=8):
    h, w = mask_bool.shape
    out = np.zeros_like(mask_bool)
    pad = np.pad(mask_bool, r_px, mode='constant', constant_values=False)
    for dy in range(-r_px, r_px + 1):
        for dx in range(-r_px, r_px + 1):
            if dx*dx + dy*dy <= r_px*r_px:
                out |= pad[r_px+dy:r_px+dy+h, r_px+dx:r_px+dx+w]
    return out

def fx_mask_from_diff(img, bg, thr=0.035):
    h = min(img.shape[0], bg.shape[0])
    w = min(img.shape[1], bg.shape[1], 799)
    diff = np.abs(img[:h, :w] - bg[:h, :w]).max(axis=-1)
    m = diff > thr
    m[:44, :] = False
    m[-36:, :] = False
    return m, img[:h, :w], bg[:h, :w]

def ring_stats(p):
    im = load_rgb(p)
    c = im[44:-36, 8:-8].reshape(-1, 3)
    mx = c.max(1); g = c[:, 1]
    fx = c[(mx > 0.55) & (mx - g > 0.25)]
    if len(fx) == 0:
        return {'fx_pct': 0.0, 'mean': [0.0, 0.0, 0.0], 'rb': 0.0, 'nw': round(float((c.min(1) > 0.85).mean() * 100), 2)}
    rb = fx[:, 0] / np.maximum(fx[:, 2], 1e-3)
    return {
        'fx_pct': round(float(len(fx) / len(c) * 100.0), 1),
        'mean': [round(float(x), 3) for x in fx.mean(0)],
        'rb': round(float(np.median(rb)), 2),
        'nw': round(float((c.min(1) > 0.85).mean() * 100.0), 2),
    }

font_title = ImageFont.truetype('msyhbd.ttc', 22)
font_lbl   = ImageFont.truetype('msyhbd.ttc', 15)
font_sm    = ImageFont.truetype('msyh.ttc', 12)

# Visual detail metrics calibrated against a reference render.
#   D1 sharp   : mean(|grad(I-BG)|) / mean(|I-BG|) inside FX mask  (catches fog / flat slabs)
#   D2 hf      : mean(|laplacian(I-BG)|) / mean(|I-BG|)            (catches missing brushstrokes / jagged edges / shards)
#   D3 std/dark: std(luma) & dark-ink fraction (dluma < -0.02)     (catches flat contrast & missing dark ink)
#   D4 spots   : high-pass bright peak connected-component area    (catches oversized soft glowing orbs & missing fine sparks)
DETAIL_THRESH = {
    'sharp_min': 0.56,
    'hf_min': 0.445,
    'unit_std_min': 0.55,
    'comp_std_min': 0.72,
    'unit_dark_src_min': 20.0,
    'unit_dark_ratio_min': 0.25,
    'comp_dark_src_min': 12.0,
    'comp_dark_ratio_min': 0.50,
    'spot_med_ratio_max': 2.25,
    'spot_cnt_ratio_min': 0.25,
}

def detail_metrics(im, bg, m):
    if not m.any():
        return {'sharp': 0.0, 'hf': 0.0, 'luma_std': 0.0, 'dark_pct': 0.0}
    delta = im - bg
    dlum = 0.2126 * delta[..., 0] + 0.7152 * delta[..., 1] + 0.0722 * delta[..., 2]
    dmag = np.linalg.norm(delta, axis=-1)
    dmean = max(1e-4, float(dmag[m].mean()))
    gx = np.zeros_like(delta); gy = np.zeros_like(delta)
    gx[:, 1:-1] = 0.5 * (delta[:, 2:] - delta[:, :-2])
    gy[1:-1, :] = 0.5 * (delta[2:, :] - delta[:-2, :])
    gmag = np.sqrt((gx * gx + gy * gy).sum(axis=-1))
    lap = np.zeros_like(delta)
    lap[1:-1, 1:-1] = 4.0 * delta[1:-1, 1:-1] - delta[:-2, 1:-1] - delta[2:, 1:-1] - delta[1:-1, :-2] - delta[1:-1, 2:]
    lapmag = np.linalg.norm(lap, axis=-1)
    lum = 0.2126 * im[..., 0] + 0.7152 * im[..., 1] + 0.0722 * im[..., 2]
    return {
        'sharp': round(float(gmag[m].mean()) / dmean, 4),
        'hf': round(float(lapmag[m].mean()) / dmean, 4),
        'luma_std': round(float(lum[m].std()), 4),
        'dark_pct': round(float((dlum[m] < -0.02).mean() * 100.0), 1),
    }

def spot_metrics(im, bg, m):
    if not m.any():
        return {'med': 0.0, 'cnt': 0}
    dlum = 0.2126 * (im[..., 0] - bg[..., 0]) + 0.7152 * (im[..., 1] - bg[..., 1]) + 0.0722 * (im[..., 2] - bg[..., 2])
    pad = 6
    a = np.pad(dlum, pad, mode='edge')
    cs = np.cumsum(np.cumsum(a, axis=0), axis=1)
    cs0 = np.pad(cs, ((1, 0), (1, 0)), mode='constant')
    k = 2 * pad + 1
    blur = (cs0[k:, k:] - cs0[:-k, k:] - cs0[k:, :-k] + cs0[:-k, :-k]) / (k * k)
    hp = ((dlum - blur) > 0.055) & m
    H, W = hp.shape
    vis = np.zeros_like(hp)
    ys, xs = np.where(hp)
    sizes = []
    for y, x in zip(ys, xs):
        if vis[y, x]:
            continue
        q = deque([(int(y), int(x))])
        vis[y, x] = True
        cnt = 0
        while q:
            cy, cx = q.popleft()
            cnt += 1
            for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
                ny, nx = cy + dy, cx + dx
                if 0 <= ny < H and 0 <= nx < W and hp[ny, nx] and not vis[ny, nx]:
                    vis[ny, nx] = True
                    q.append((ny, nx))
        if 2 <= cnt <= 250:
            sizes.append(cnt)
    return {'med': round(float(np.median(sizes)), 1) if len(sizes) >= 6 else 0.0, 'cnt': len(sizes)}

all_moves_pass = True
summary = {}

for mv in moves:
    gates = mv.get('gates')
    if not gates:
        continue
    mid = mv['id']
    mlbl = mv.get('label', mid)
    mraw = raw_root / mid
    views = gates.get('views', ['ingame', 'oblique'])
    units = gates.get('units', [])
    full_frames = gates.get('fullFrames', [])
    comp_metric = gates.get('compositeMetric', 'diff')
    comp_rgb_gate = gates.get('compositeRgbGate', True)
    sheet_pfx = gates.get('sheetPrefix', f'r1-{mid}')

    print(f"\\n==================== GATES [{mid}: {mlbl}] ({plan_arg}) ====================")

    # 0. Zero-FX background parity
    bg_check = {}
    bg_all_pass = True
    sample_bg_tag = (full_frames[0]['tag'] if full_frames else None)
    for vw in views:
        # Prefer first full frame bg, else first unit bg
        p_s = (mraw / f'bgfull_{vw}_src_{sample_bg_tag}.png') if sample_bg_tag else None
        p_n = (mraw / f'bgfull_{vw}_nr_{sample_bg_tag}.png') if sample_bg_tag else None
        if not (p_s and p_s.is_file()):
            t0 = (units[0].get('times') or gates.get('isoTimes'))[0]['tag']
            p_s = mraw / f'bg_{vw}_src_{t0}.png'
            p_n = mraw / f'bg_{vw}_nr_{t0}.png'
        bs = load_rgb(p_s)[44:-36, :799]
        bn = load_rgb(p_n)[44:-36, :799]
        ms, mn = bs.mean((0, 1)), bn.mean((0, 1))
        diff = mn - ms
        ok = bool(np.abs(diff).max() <= 0.03)
        bg_all_pass = bg_all_pass and ok
        bg_check[vw] = {'src': [round(float(x), 3) for x in ms], 'nr': [round(float(x), 3) for x in mn], 'diff': [round(float(x), 3) for x in diff], 'pass': ok}
        print(f"  BG {vw:7s}: SRC={bg_check[vw]['src']} NR={bg_check[vw]['nr']} diff={bg_check[vw]['diff']} [{'PASS' if ok else 'FAIL'}]")

    # 1. Per-unit IoU + RGB + dBg + Detail (sharp, hf, std, dark)
    unit_table = {}
    iou_fails, rgb_fails, dbg_fails = [], [], []
    u_sharp_fails, u_hf_fails, u_std_fails, u_dark_fails = [], [], [], []
    min_iou, max_drgb, max_ddbg_pct = 1.0, 0.0, 0.0
    min_u_sharp, min_u_hf, min_u_std = 9.9, 9.9, 9.9
    total_cells = 0

    for u in units:
        utag, ulbl = u['tag'], u['label']
        u_views = u.get('views', views)
        u_times = u.get('times') or gates.get('isoTimes', [])
        unit_table[utag] = {'label': ulbl, 'cells': {}}
        print(f"  [{utag}] {ulbl}")
        for vw in u_views:
            for tm in u_times:
                ttag = tm['tag']
                bg_s = load_rgb(mraw / f'bg_{vw}_src_{ttag}.png')
                bg_n = load_rgb(mraw / f'bg_{vw}_nr_{ttag}.png')
                im_s = load_rgb(mraw / f'iso_{vw}_src_{utag}_{ttag}.png')
                im_n = load_rgb(mraw / f'iso_{vw}_nr_{utag}_{ttag}.png')
                ms, isrc, bsrc = fx_mask_from_diff(im_s, bg_s)
                mn, inr,  bnr  = fx_mask_from_diff(im_n, bg_n)
                valid_px = (ms.shape[0] - 80) * ms.shape[1]
                src_pct = float(ms.sum() / valid_px * 100.0)
                nr_pct  = float(mn.sum() / valid_px * 100.0)
                ds = dilate_mask_px(ms, 8)
                dn = dilate_mask_px(mn, 8)
                inter = int((ds & dn).sum())
                union = int((ds | dn).sum())
                iou = float(inter / union) if union > 0 else (1.0 if src_pct == 0 and nr_pct == 0 else 0.0)

                s_rgb = isrc[ms].mean(axis=0) if ms.any() else np.zeros(3)
                n_rgb = inr[mn].mean(axis=0)  if mn.any() else np.zeros(3)
                d_rgb = n_rgb - s_rgb
                err_rgb = float(np.abs(d_rgb).max())

                s_dbg = float(np.abs(isrc[ms] - bsrc[ms]).mean()) if ms.any() else 0.0
                n_dbg = float(np.abs(inr[mn] - bnr[mn]).mean())   if mn.any() else 0.0
                dbg_rel = float((n_dbg - s_dbg) / max(1e-5, s_dbg) * 100.0) if s_dbg > 1e-5 else (0.0 if n_dbg <= 1e-5 else 999.0)

                dm_s = detail_metrics(isrc, bsrc, ms)
                dm_n = detail_metrics(inr, bnr, mn)
                sh_r = float(dm_n['sharp'] / max(1e-4, dm_s['sharp'])) if dm_s['sharp'] > 1e-4 else 1.0
                hf_r = float(dm_n['hf'] / max(1e-4, dm_s['hf'])) if dm_s['hf'] > 1e-4 else 1.0
                st_r = float(dm_n['luma_std'] / max(1e-4, dm_s['luma_std'])) if dm_s['luma_std'] > 1e-4 else 1.0
                dk_r = float(dm_n['dark_pct'] / max(1e-4, dm_s['dark_pct'])) if dm_s['dark_pct'] >= DETAIL_THRESH['unit_dark_src_min'] else 1.0

                ok_iou = iou >= 0.50
                ok_rgb = err_rgb <= 0.05
                ok_dbg = abs(dbg_rel) <= 20.0
                ok_sh  = sh_r >= DETAIL_THRESH['sharp_min']
                ok_hf  = hf_r >= DETAIL_THRESH['hf_min']
                ok_st  = st_r >= DETAIL_THRESH['unit_std_min']
                ok_dk  = (dm_s['dark_pct'] < DETAIL_THRESH['unit_dark_src_min']) or (dk_r >= DETAIL_THRESH['unit_dark_ratio_min'])
                ok_det = ok_sh and ok_hf and ok_st and ok_dk
                ok_all = ok_iou and ok_rgb and ok_dbg and ok_det

                total_cells += 1
                min_iou = min(min_iou, iou)
                max_drgb = max(max_drgb, err_rgb)
                max_ddbg_pct = max(max_ddbg_pct, abs(dbg_rel))
                min_u_sharp = min(min_u_sharp, sh_r)
                min_u_hf = min(min_u_hf, hf_r)
                min_u_std = min(min_u_std, st_r)
                if not ok_iou: iou_fails.append(f'{utag}/{vw[:3]}@{ttag}={iou:.3f}')
                if not ok_rgb: rgb_fails.append(f'{utag}/{vw[:3]}@{ttag}=({d_rgb[0]:+.3f},{d_rgb[1]:+.3f},{d_rgb[2]:+.3f})')
                if not ok_dbg: dbg_fails.append(f'{utag}/{vw[:3]}@{ttag}={dbg_rel:+.1f}%')
                if not ok_sh:  u_sharp_fails.append(f'{utag}/{vw[:3]}@{ttag}={sh_r:.2f}')
                if not ok_hf:  u_hf_fails.append(f'{utag}/{vw[:3]}@{ttag}={hf_r:.2f}')
                if not ok_st:  u_std_fails.append(f'{utag}/{vw[:3]}@{ttag}={st_r:.2f}')
                if not ok_dk:  u_dark_fails.append(f'{utag}/{vw[:3]}@{ttag}={dm_n["dark_pct"]:.1f}%/{dm_s["dark_pct"]:.1f}%')

                ckey = f'{vw}_{ttag}'
                unit_table[utag]['cells'][ckey] = {
                    'view': vw, 'tag': ttag, 'label': tm.get('label', ttag),
                    'iou': round(iou, 3), 'src_fx_pct': round(src_pct, 2), 'nr_fx_pct': round(nr_pct, 2),
                    'src_rgb': [round(float(x), 3) for x in s_rgb], 'nr_rgb': [round(float(x), 3) for x in n_rgb],
                    'd_rgb': [round(float(x), 3) for x in d_rgb], 'max_d_rgb': round(err_rgb, 3),
                    'src_dbg': round(s_dbg, 4), 'nr_dbg': round(n_dbg, 4), 'dbg_rel_pct': round(dbg_rel, 1),
                    'detail_src': dm_s, 'detail_nr': dm_n,
                    'sharp_ratio': round(sh_r, 3), 'hf_ratio': round(hf_r, 3), 'std_ratio': round(st_r, 3), 'dark_ratio': round(dk_r, 3),
                    'ok_iou': ok_iou, 'ok_rgb': ok_rgb, 'ok_dbg': ok_dbg,
                    'ok_sharp': ok_sh, 'ok_hf': ok_hf, 'ok_std': ok_st, 'ok_dark': ok_dk, 'ok_detail': ok_det,
                    'pass': ok_all,
                }
                flags = ('I' if not ok_iou else '') + ('C' if not ok_rgb else '') + ('A' if not ok_dbg else '') + ('S' if not ok_sh else '') + ('H' if not ok_hf else '') + ('T' if not ok_st else '') + ('K' if not ok_dk else '')
                st_flag = 'PASS' if ok_all else ('!' + flags)
                print(f"    {vw[:3]}@{ttag:8s}: IoU={iou:.2f} dBg={dbg_rel:+5.1f}% dRGB=({d_rgb[0]:+.3f},{d_rgb[1]:+.3f},{d_rgb[2]:+.3f}) | sh={sh_r:.2f} hf={hf_r:.2f} std={st_r:.2f} dk={dm_s['dark_pct']:4.1f}/{dm_n['dark_pct']:4.1f}% [{st_flag}]")

    layer_detail_fails = len(u_sharp_fails) + len(u_hf_fails) + len(u_std_fails) + len(u_dark_fails)
    layer_all_pass = (len(iou_fails) == 0 and len(rgb_fails) == 0 and len(dbg_fails) == 0 and layer_detail_fails == 0)
    print(f"  PER_UNIT ({total_cells} cells): IoU={len(iou_fails)}(min={min_iou:.3f}) RGB={len(rgb_fails)}(max={max_drgb:.3f}) dBg={len(dbg_fails)}(max={max_ddbg_pct:.1f}%) | DETAIL sh={len(u_sharp_fails)}(min={min_u_sharp:.2f}) hf={len(u_hf_fails)}(min={min_u_hf:.2f}) std={len(u_std_fails)}(min={min_u_std:.2f}) dk={len(u_dark_fails)} -> {'PASS' if layer_all_pass else 'FAIL'}")

    # 2. Composite check (fx%, RGB, + Detail D1..D4)
    full_metrics = {}
    comp_fails = []
    comp_detail_fails = []
    for vw in views:
        full_metrics[vw] = {}
        for ff in full_frames:
            tag, lbl = ff['tag'], ff['label']
            ps = mraw / f'full_{vw}_src_{tag}.png'
            pn = mraw / f'full_{vw}_nr_{tag}.png'
            bs = load_rgb(mraw / f'bgfull_{vw}_src_{tag}.png')
            bn = load_rgb(mraw / f'bgfull_{vw}_nr_{tag}.png')
            ims, imn = load_rgb(ps), load_rgb(pn)
            ms_diff, isrc, bsrc = fx_mask_from_diff(ims, bs)
            mn_diff, inr,  bnr  = fx_mask_from_diff(imn, bn)
            valid_px = (ms_diff.shape[0] - 80) * ms_diff.shape[1]
            diff_src_pct = round(float(ms_diff.sum() / valid_px * 100.0), 2)
            diff_nr_pct  = round(float(mn_diff.sum() / valid_px * 100.0), 2)
            diff_s_rgb = [round(float(x), 3) for x in (isrc[ms_diff].mean(0) if ms_diff.any() else np.zeros(3))]
            diff_n_rgb = [round(float(x), 3) for x in (inr[mn_diff].mean(0) if mn_diff.any() else np.zeros(3))]

            rs_s, rs_n = ring_stats(ps), ring_stats(pn)
            if comp_metric == 'ring':
                s_pct, n_pct = rs_s['fx_pct'], rs_n['fx_pct']
                s_rgb_c, n_rgb_c = rs_s['mean'], rs_n['mean']
            else:
                s_pct, n_pct = diff_src_pct, diff_nr_pct
                s_rgb_c, n_rgb_c = diff_s_rgb, diff_n_rgb

            dm_s = detail_metrics(isrc, bsrc, ms_diff)
            dm_n = detail_metrics(inr, bnr, mn_diff)
            sp_s = spot_metrics(isrc, bsrc, ms_diff)
            sp_n = spot_metrics(inr, bnr, mn_diff)
            sh_r = float(dm_n['sharp'] / max(1e-4, dm_s['sharp'])) if dm_s['sharp'] > 1e-4 else 1.0
            hf_r = float(dm_n['hf'] / max(1e-4, dm_s['hf'])) if dm_s['hf'] > 1e-4 else 1.0
            st_r = float(dm_n['luma_std'] / max(1e-4, dm_s['luma_std'])) if dm_s['luma_std'] > 1e-4 else 1.0
            dk_r = float(dm_n['dark_pct'] / max(1e-4, dm_s['dark_pct'])) if dm_s['dark_pct'] >= DETAIL_THRESH['comp_dark_src_min'] else 1.0
            sp_med_r = float(sp_n['med'] / max(1.0, sp_s['med'])) if (sp_s['cnt'] >= 30 and sp_n['cnt'] >= 15 and sp_s['med'] > 0) else 1.0
            sp_cnt_r = float(sp_n['cnt'] / max(1, sp_s['cnt'])) if sp_s['cnt'] >= 100 else 1.0

            fx_rel = (n_pct - s_pct) / max(0.1, s_pct) * 100.0
            drgb = [round(n_rgb_c[i] - s_rgb_c[i], 3) for i in range(3)]
            max_c = max(abs(x) for x in drgb)
            gated = bool(ff.get('gated', True))
            ok_fx = abs(fx_rel) <= 25.0
            ok_c = (max_c <= 0.05) if comp_rgb_gate else True
            ok_sh = sh_r >= DETAIL_THRESH['sharp_min']
            ok_hf = hf_r >= DETAIL_THRESH['hf_min']
            ok_st = st_r >= DETAIL_THRESH['comp_std_min']
            ok_dk = (dm_s['dark_pct'] < DETAIL_THRESH['comp_dark_src_min']) or (dk_r >= DETAIL_THRESH['comp_dark_ratio_min'])
            ok_sp_med = (sp_s['cnt'] < 30 or sp_n['cnt'] < 15 or sp_s['med'] <= 0) or (sp_med_r <= DETAIL_THRESH['spot_med_ratio_max'])
            ok_sp_cnt = (sp_s['cnt'] < 100) or (sp_cnt_r >= DETAIL_THRESH['spot_cnt_ratio_min'])
            ok_det = ok_sh and ok_hf and ok_st and ok_dk and ok_sp_med and ok_sp_cnt
            if gated and (not ok_fx or not ok_c):
                comp_fails.append(f'{vw[:3]}/{tag}:fx={fx_rel:+.1f}%,rgb={drgb}')
            if gated and not ok_det:
                dtags = []
                if not ok_sh: dtags.append(f'sh={sh_r:.2f}')
                if not ok_hf: dtags.append(f'hf={hf_r:.2f}')
                if not ok_st: dtags.append(f'std={st_r:.2f}')
                if not ok_dk: dtags.append(f'dk={dm_n["dark_pct"]:.1f}/{dm_s["dark_pct"]:.1f}%')
                if not ok_sp_med: dtags.append(f'spMed={sp_n["med"]:.1f}/{sp_s["med"]:.1f}({sp_med_r:.2f}x)')
                if not ok_sp_cnt: dtags.append(f'spCnt={sp_n["cnt"]}/{sp_s["cnt"]}({sp_cnt_r:.2f})')
                comp_detail_fails.append(f'{vw[:3]}/{tag}:' + ','.join(dtags))
            full_metrics[vw][tag] = {
                'metric': comp_metric,
                'src_fx_pct': s_pct, 'nr_fx_pct': n_pct, 'fx_rel_pct': round(fx_rel, 1),
                'src_rgb': s_rgb_c, 'nr_rgb': n_rgb_c, 'd_rgb': drgb,
                'ring_src': rs_s, 'ring_nr': rs_n,
                'diff_src_pct': diff_src_pct, 'diff_nr_pct': diff_nr_pct,
                'detail_src': dm_s, 'detail_nr': dm_n, 'spots_src': sp_s, 'spots_nr': sp_n,
                'sharp_ratio': round(sh_r, 3), 'hf_ratio': round(hf_r, 3), 'std_ratio': round(st_r, 3),
                'dark_ratio': round(dk_r, 3), 'spot_med_ratio': round(sp_med_r, 3), 'spot_cnt_ratio': round(sp_cnt_r, 3),
                'gated': gated, 'ok_fx': ok_fx, 'ok_rgb': ok_c,
                'ok_sharp': ok_sh, 'ok_hf': ok_hf, 'ok_std': ok_st, 'ok_dark': ok_dk,
                'ok_spot_med': ok_sp_med, 'ok_spot_cnt': ok_sp_cnt, 'ok_detail': ok_det,
                'pass': (ok_fx and ok_c and ok_det),
            }
            if gated:
                dflags = ('S' if not ok_sh else '') + ('H' if not ok_hf else '') + ('T' if not ok_st else '') + ('K' if not ok_dk else '') + ('P' if not ok_sp_med else '') + ('N' if not ok_sp_cnt else '')
                print(f"  COMP {vw:7s} {tag:10s}: fx {s_pct:5.2f}/{n_pct:5.2f}% ({fx_rel:+5.1f}%)[{'OK' if ok_fx else 'NG'}] dRGB={drgb}[{'OK' if ok_c else 'NG'}] | sh={sh_r:.2f} hf={hf_r:.2f} std={st_r:.2f} dk={dm_s['dark_pct']:4.1f}/{dm_n['dark_pct']:4.1f}% sp={sp_s['med']:.0f}({sp_s['cnt']})/{sp_n['med']:.0f}({sp_n['cnt']}) [{'OK' if ok_det else '!' + dflags}]")

    comp_all_pass = (len(comp_fails) == 0 and len(comp_detail_fails) == 0)
    move_pass = bg_all_pass and layer_all_pass and comp_all_pass
    all_moves_pass = all_moves_pass and move_pass
    print(f"  MOVE_GATE [{mid}]: {'PASS' if move_pass else 'FAIL'} (bg={bg_all_pass}, units={layer_all_pass}, comp={comp_all_pass}, comp_det_fails={len(comp_detail_fails)})")

    # 3. Compose per-unit comparison sheet (handles arbitrary variable column counts per unit!)
    if units:
        max_cols = max(len(u.get('views', views)) * len(u.get('times') or gates.get('isoTimes', [])) for u in units)
        tw, th = 276, 220
        gap, left_w, hdr_h, cell_top, cell_foot, row_gap = 6, 190, 48, 22, 54, 12
        W_l = left_w + max_cols * (tw + gap) + 12
        H_l = hdr_h + len(units) * (cell_top + 2 * th + cell_foot + row_gap) + 12
        c_lay = Image.new('RGB', (W_l, H_l), (14, 17, 23))
        dr = ImageDraw.Draw(c_lay)
        dr.text((16, 10), f'{mlbl} 逐层/单元对照（IoU>=0.50 · |dRGB|<=0.05 · |dBg|<=20% · 细节 sh>=0.56 hf>=0.445 std>=0.55，{plan_arg}）', fill=(242, 246, 252), font=font_title)
        y_cur = hdr_h
        for u in units:
            utag, ulbl = u['tag'], u['label']
            row_h = cell_top + 2 * th + cell_foot
            dr.rectangle([8, y_cur + 4, left_w - 8, y_cur + row_h - 4], fill=(24, 30, 42), outline=(72, 88, 118), width=2)
            parts = ulbl.split(' / ')
            dr.text((14, y_cur + 120), parts[0][:20], fill=(165, 210, 255), font=font_lbl)
            dr.text((14, y_cur + 148), 'vs', fill=(150, 160, 178), font=font_sm)
            dr.text((14, y_cur + 168), (parts[1] if len(parts) > 1 else utag)[:20], fill=(225, 185, 255), font=font_lbl)
            dr.text((14, y_cur + 210), '上: 原作 Relink', fill=(150, 195, 240), font=font_sm)
            dr.text((14, y_cur + 230), '下: NR 原生', fill=(215, 175, 245), font=font_sm)
            ci = 0
            for vw in u.get('views', views):
                vlbl = '背后' if vw == 'ingame' else ('斜上' if vw == 'oblique' else vw)
                for tm in (u.get('times') or gates.get('isoTimes', [])):
                    ttag = tm['tag']
                    cx = left_w + ci * (tw + gap)
                    dr.text((cx + 4, y_cur + 2), f"{vlbl} {tm.get('label', ttag)}", fill=(215, 226, 245), font=font_sm)
                    p_s = mraw / f'iso_{vw}_src_{utag}_{ttag}.png'
                    p_n = mraw / f'iso_{vw}_nr_{utag}_{ttag}.png'
                    c_lay.paste(Image.open(p_s).convert('RGB').resize((tw, th), Image.LANCZOS), (cx, y_cur + cell_top))
                    c_lay.paste(Image.open(p_n).convert('RGB').resize((tw, th), Image.LANCZOS), (cx, y_cur + cell_top + th))
                    cell = unit_table[utag]['cells'][f'{vw}_{ttag}']
                    d = cell['d_rgb']
                    c1 = (115, 240, 170) if (cell['ok_iou'] and cell['ok_dbg']) else (255, 115, 115)
                    c2 = (115, 240, 170) if cell['ok_rgb'] else (255, 115, 115)
                    c3 = (115, 240, 170) if cell['ok_detail'] else (255, 115, 115)
                    dr.text((cx + 3, y_cur + cell_top + 2 * th + 2),  f"IoU={cell['iou']:.2f} dBg={cell['dbg_rel_pct']:+.1f}% ({cell['src_dbg']:.2f}/{cell['nr_dbg']:.2f})", fill=c1, font=font_sm)
                    dr.text((cx + 3, y_cur + cell_top + 2 * th + 18), f"dRGB=({d[0]:+.3f},{d[1]:+.3f},{d[2]:+.3f})", fill=c2, font=font_sm)
                    dr.text((cx + 3, y_cur + cell_top + 2 * th + 34), f"sh={cell['sharp_ratio']:.2f} hf={cell['hf_ratio']:.2f} std={cell['std_ratio']:.2f} dk={cell['detail_nr']['dark_pct']:.0f}%", fill=c3, font=font_sm)
                    ci += 1
            y_cur += row_h + row_gap
        lay_out = out_dir / f'{sheet_pfx}-layer-compare.png'
        c_lay.save(lay_out)
        print('  SAVED:', lay_out)

    # 4. Compose composite contact sheets per view
    for vw in views:
        vlbl = '背后实机视角' if vw == 'ingame' else ('斜上视角' if vw == 'oblique' else vw)
        sname = 'behind' if vw == 'ingame' else vw
        tw2, th2 = 340, 272
        gap2, lw2, hh2, ch2, fh2 = 6, 128, 46, 28, 48
        W2 = lw2 + len(full_frames) * tw2 + max(0, len(full_frames) - 1) * gap2 + 12
        H2 = hh2 + ch2 + 2 * (th2 + fh2) + gap2 + 14
        cv = Image.new('RGB', (W2, H2), (14, 17, 23))
        d2 = ImageDraw.Draw(cv)
        d2.text((16, 10), f'{mlbl} 合成对照 · {vlbl}（上: 原作 Relink / 下: NR 原生 {plan_arg}）', fill=(242, 246, 252), font=font_title)
        y0 = hh2 + ch2
        y1 = y0 + th2 + fh2 + gap2
        d2.rectangle([10, y0 + 86, lw2 - 10, y0 + 182], fill=(42, 72, 118), outline=(105, 165, 245), width=2)
        d2.text((20, y0 + 104), '原作 Relink', fill=(235, 245, 255), font=font_lbl)
        d2.text((20, y0 + 130), '游戏画面', fill=(185, 220, 255), font=font_sm)
        d2.text((20, y0 + 150), '(Hable+Bloom)', fill=(165, 200, 245), font=font_sm)
        d2.rectangle([10, y1 + 86, lw2 - 10, y1 + 182], fill=(82, 42, 108), outline=(210, 145, 255), width=2)
        d2.text((20, y1 + 104), 'NR 原生', fill=(250, 235, 255), font=font_lbl)
        d2.text((20, y1 + 130), '校准模拟', fill=(230, 195, 255), font=font_sm)
        d2.text((20, y1 + 150), f'({plan_arg})', fill=(205, 175, 240), font=font_sm)
        for ci, ff in enumerate(full_frames):
            tag, lbl = ff['tag'], ff['label']
            x = lw2 + ci * (tw2 + gap2)
            d2.text((x + 6, hh2 + 4), lbl, fill=(215, 225, 240), font=font_lbl)
            ps = mraw / f'full_{vw}_src_{tag}.png'
            pn = mraw / f'full_{vw}_nr_{tag}.png'
            cv.paste(Image.open(ps).convert('RGB').resize((tw2, th2), Image.LANCZOS), (x, y0))
            cv.paste(Image.open(pn).convert('RGB').resize((tw2, th2), Image.LANCZOS), (x, y1))
            fm = full_metrics[vw][tag]
            sr, nr = fm['src_rgb'], fm['nr_rgb']
            d2.text((x + 4, y0 + th2 + 2),  f"fx={fm['src_fx_pct']:.1f}% RGB=({sr[0]:.2f},{sr[1]:.2f},{sr[2]:.2f})", fill=(175, 205, 240), font=font_sm)
            d2.text((x + 4, y0 + th2 + 16), f"sh={fm['detail_src']['sharp']:.2f} hf={fm['detail_src']['hf']:.2f} std={fm['detail_src']['luma_std']:.2f} dk={fm['detail_src']['dark_pct']:.0f}%", fill=(150, 180, 220), font=font_sm)
            d2.text((x + 4, y0 + th2 + 30), f"spots={fm['spots_src']['med']:.0f}px({fm['spots_src']['cnt']}) R/B={fm['ring_src']['rb']:.2f}", fill=(140, 170, 210), font=font_sm)
            col_r = (115, 240, 170) if (not fm['gated'] or (fm['ok_fx'] and fm['ok_rgb'])) else (255, 120, 120)
            col_d = (115, 240, 170) if (not fm['gated'] or fm['ok_detail']) else (255, 120, 120)
            d2.text((x + 4, y1 + th2 + 2),  f"fx={fm['nr_fx_pct']:.1f}%({fm['fx_rel_pct']:+.0f}%) dRGB=({fm['d_rgb'][0]:+.2f},{fm['d_rgb'][1]:+.2f},{fm['d_rgb'][2]:+.2f})", fill=col_r, font=font_sm)
            d2.text((x + 4, y1 + th2 + 16), f"sh={fm['sharp_ratio']:.2f} hf={fm['hf_ratio']:.2f} std={fm['std_ratio']:.2f} dk={fm['detail_nr']['dark_pct']:.0f}%", fill=col_d, font=font_sm)
            d2.text((x + 4, y1 + th2 + 30), f"spots={fm['spots_nr']['med']:.0f}px({fm['spots_nr']['cnt']}) R/B={fm['ring_nr']['rb']:.2f}", fill=col_d, font=font_sm)
        op = out_dir / f'{sheet_pfx}-compare-{sname}.png'
        cv.save(op)
        print('  SAVED:', op)

    # 5. Optional axes sheet
    if do_axes and gates.get('axesFrames'):
        afs = gates['axesFrames']
        tw3, th3 = 360, 288
        gap3, lw3, hh3, ch3 = 6, 120, 46, 26
        W3 = lw3 + len(afs) * len(views) * (tw3 + gap3) + 12
        H3 = hh3 + ch3 + 2 * th3 + gap3 + 16
        ca = Image.new('RGB', (W3, H3), (14, 17, 23))
        da = ImageDraw.Draw(ca)
        da.text((16, 10), f'{mlbl} 坐标轴与出生点对齐校验（上: 原作 / 下: NR {plan_arg}）', fill=(242, 246, 252), font=font_title)
        da.text((18, hh3 + ch3 + 120), '原作 Relink', fill=(155, 200, 245), font=font_lbl)
        da.text((18, hh3 + ch3 + th3 + gap3 + 120), 'NR 原生', fill=(225, 185, 255), font=font_lbl)
        ci = 0
        for vw in views:
            vlbl = '背后' if vw == 'ingame' else ('斜上' if vw == 'oblique' else vw)
            for af in afs:
                x = lw3 + ci * (tw3 + gap3)
                da.text((x + 4, hh3 + 4), f"{vlbl} {af['label']}", fill=(215, 225, 240), font=font_lbl)
                ca.paste(Image.open(mraw / f"axes_{vw}_src_{af['tag']}.png").convert('RGB').resize((tw3, th3), Image.LANCZOS), (x, hh3 + ch3))
                ca.paste(Image.open(mraw / f"axes_{vw}_nr_{af['tag']}.png").convert('RGB').resize((tw3, th3), Image.LANCZOS), (x, hh3 + ch3 + th3 + gap3))
                ci += 1
        ao = out_dir / f'{sheet_pfx}-axes.png'
        ca.save(ao)
        print('  SAVED:', ao)

    summary[mid] = {
        'label': mlbl, 'bg': bg_check, 'bg_all_pass': bg_all_pass,
        'units': unit_table, 'unit_cells': total_cells, 'layer_all_pass': layer_all_pass,
        'min_iou': round(min_iou, 3), 'max_drgb': round(max_drgb, 3), 'max_ddbg_pct': round(max_ddbg_pct, 1),
        'min_u_sharp': round(min_u_sharp, 3), 'min_u_hf': round(min_u_hf, 3), 'min_u_std': round(min_u_std, 3),
        'iou_fails': iou_fails, 'rgb_fails': rgb_fails, 'dbg_fails': dbg_fails,
        'u_sharp_fails': u_sharp_fails, 'u_hf_fails': u_hf_fails, 'u_std_fails': u_std_fails, 'u_dark_fails': u_dark_fails,
        'full': full_metrics, 'comp_all_pass': comp_all_pass, 'comp_fails': comp_fails, 'comp_detail_fails': comp_detail_fails,
        'detail_thresholds': DETAIL_THRESH,
        'overall_pass': move_pass,
    }
    (out_dir / f'{sheet_pfx}-metrics.json').write_text(json.dumps(summary[mid], indent=2, ensure_ascii=False), encoding='utf-8')

(out_dir / f'{out_sub}-summary.json').write_text(json.dumps({'overall_pass': all_moves_pass, 'plan': plan_arg, 'moves': summary}, indent=2, ensure_ascii=False), encoding='utf-8')
print(f"\\nOVERALL_GATES ({plan_arg}): {'PASS' if all_moves_pass else 'FAIL'}")
if strict_exit and not all_moves_pass:
    raise SystemExit(1)
`;

execFileSync('py', [
  '-3.11', '-c', pyScript,
  W, rawRoot, planArg, onlyMove || '', strictExit ? '1' : '0', captureAxes ? '1' : '0', outSub
], { stdio: 'inherit' });
