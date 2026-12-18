"""Stick-figure check of a retarget: orange = source (mirrored, scaled), blue = NR c0000, red = NR weapon axis.
Rows: front (x/y), side (z/y). Columns: evenly spaced frames plus the given extra times (e.g. hits).
usage (module): stick(src_dir, ret_dir, out_png, extra_times=())"""
import json
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageFont

DATA = Path(__file__).resolve().parent / 'data'
NRB = ['Pelvis', 'Spine', 'Spine1', 'Spine2', 'Neck', 'Head', 'L_Clavicle', 'L_UpperArm', 'L_Forearm', 'L_Hand', 'R_Clavicle',
       'R_UpperArm', 'R_Forearm', 'R_Hand', 'L_Thigh', 'L_Calf', 'L_Foot', 'L_Toe0', 'R_Thigh', 'R_Calf', 'R_Foot', 'R_Toe0']
PB = ['_000', '_001', '_002', '_003', '_004', '_005', '_003', '_00b', '_00c', '_00d', '_003', '_007', '_008', '_009', '_012',
      '_013', '_014', '_015', '_00e', '_00f', '_010', '_011']
EDGES = [(0, 1), (1, 2), (2, 3), (3, 4), (4, 5), (3, 6), (6, 7), (7, 8), (8, 9), (3, 10), (10, 11), (11, 12), (12, 13), (0, 14),
         (14, 15), (15, 16), (16, 17), (0, 18), (18, 19), (19, 20), (20, 21)]


def stick(src_dir, ret_dir, out_png, extra_times=()):
    src, dst = Path(src_dir), Path(ret_dir)
    nat = json.loads((DATA / 'native-571103.json').read_text('utf-8')); N = {n: i for i, n in enumerate(nat['names'])}
    meta = json.loads((src / 'meta.json').read_text('utf-8')); P = {n: i for i, n in enumerate(meta['names'])}
    pose = np.load(src / 'pose.npy'); weap = np.load(src / 'weapon.npy')
    T = np.load(dst / 'T.npy'); G = np.load(dst / 'G.npy'); r = json.loads((dst / 'retarget.json').read_text('utf-8'))
    B = np.diag([1.0, 1.0, -1.0]); sc = r['scale']; F = T.shape[0]
    picks = sorted(set(int(x) for x in np.linspace(0, F - 1, 10)) | {min(F - 1, round(t * 60)) for t in extra_times})
    CW, CH, PX = 240, 330, 85
    img = Image.new('RGB', (len(picks) * CW, 2 * CH), 'white'); d = ImageDraw.Draw(img)
    try: font = ImageFont.truetype('msyh.ttc', 13)
    except OSError: font = ImageFont.load_default()
    tip = np.array(meta['bladeTip']); mid = np.array(meta['bladeMid'])
    for k, fi in enumerate(picks):
        nrp = np.array([T[fi, N[b]] for b in NRB])
        w0 = T[fi, N['R_Weapon']]; w1 = w0 + G[fi, N['R_Weapon']] @ np.array([0, 1.0, 0]) * 1.2
        p0 = B @ pose[fi, P['_000']][:3, 3]; off = np.array([p0[0], 0, p0[2]])
        pzp = np.array([(B @ pose[fi, P[b]][:3, 3] - off) * sc for b in PB])
        t0 = B @ (weap[fi] @ np.append(mid, 1))[:3]; t1 = B @ (weap[fi] @ np.append(tip, 1))[:3]
        q0 = (B @ pose[fi, P['_009']][:3, 3] - off) * sc; q1 = q0 + (t1 - t0) / np.linalg.norm(t1 - t0) * 1.2
        for row, (i, j) in enumerate(((0, 1), (2, 1))):
            ox, oy = k * CW + CW / 2, row * CH + CH - 18
            pt = lambda v: (ox + v[i] * PX, oy - v[j] * PX)
            d.line([pt(np.array([-1.3, 0, -1.3])), pt(np.array([1.3, 0, 1.3]))], fill=(0, 0, 0))
            for a, b in EDGES: d.line([pt(pzp[a]), pt(pzp[b])], fill=(240, 190, 120), width=5)
            d.line([pt(q0), pt(q1)], fill=(240, 190, 120), width=5)
            for a, b in EDGES: d.line([pt(nrp[a]), pt(nrp[b])], fill=(30, 70, 200), width=2)
            d.line([pt(w0), pt(w1)], fill=(200, 20, 20), width=2)
            d.text((k * CW + 4, row * CH + 2), f"{fi / 60:.2f}s {'正面' if row == 0 else '侧面'}", fill=(0, 0, 0), font=font)
    img.save(out_png)
    return [round(fi / 60, 3) for fi in picks]
