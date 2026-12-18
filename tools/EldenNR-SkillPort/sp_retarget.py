"""World-delta retarget of a source dump (sp_relink.dump) onto NR c0000 (Y-up, faces -Z, left +X).
Same method as the PBZ pipeline: G_nr(t) = D(t) . A . T_rest, D(t) = B S(t) S_rest^T B, A = F_src_rest . F_nr_rest^T.
Relink: B = diag(1, 1, -1) (faces +Z -> -Z, weapon in the -X hand lands in NR's right hand; a reflection, so rotations
are conjugated). Height scale = NR pelvis height / source pelvis height. Root motion: planar (x, z) * scale * travel;
vertical travel stays in RootPos.  usage (module): retarget(src_dir, out_dir, travel=1.0) -> diag dict
"""
import json
from pathlib import Path
import numpy as np
from scipy.spatial.transform import Rotation as Rot

DATA = Path(__file__).resolve().parent / 'data'


def retarget(src_dir, out_dir, travel=1.0):
    SRC = Path(src_dir); OUT = Path(out_dir); OUT.mkdir(parents=True, exist_ok=True)
    TRAVEL = float(travel)
    NAT = json.loads((DATA / 'native-571103.json').read_text('utf-8'))
    meta = json.loads((SRC / 'meta.json').read_text('utf-8'))
    pose = np.load(SRC / 'pose.npy').astype(np.float64)
    rest = np.load(SRC / 'rest.npy').astype(np.float64)
    weap = np.load(SRC / 'weapon.npy').astype(np.float64)
    pn = meta['names']; P = {n: i for i, n in enumerate(pn)}
    nn = NAT['names']; npar = NAT['parents']; N = {n: i for i, n in enumerate(nn)}
    ref = NAT['referencePoses']
    B = np.diag([1.0, 1.0, -1.0])
    def ortho(m):
        u, _, vt = np.linalg.svd(m); r = u @ vt
        if np.linalg.det(r) < 0: r = u @ np.diag([1, 1, -1]) @ vt
        return r

    def frame(a, b):
        u = a / np.linalg.norm(a); v = b - u * (u @ b); v /= np.linalg.norm(v)
        return np.column_stack([u, v, np.cross(u, v)])

    def nr_world(local_rot, local_t):
        G = [None] * len(nn); T = [None] * len(nn)
        for i in range(len(nn)):
            p = npar[i]
            if p < 0: G[i] = local_rot[i]; T[i] = local_t[i]
            else: G[i] = G[p] @ local_rot[i]; T[i] = T[p] + G[p] @ local_t[i]
        return G, T
    ref_rot = [Rot.from_quat(r[3:7]).as_matrix() for r in ref]
    ref_t = [np.array(r[0:3], float) for r in ref]
    Gr, Tr = nr_world(ref_rot, ref_t)
    npos = lambda b: Tr[N[b]]
    ppos = lambda b: B @ rest[P[b]][:3, 3]
    prot_rest = {b: ortho(rest[P[b]][:3, :3]) for b in pn}

    UP = np.array([0, 1, 0.]); FWD = np.array([0, 0, -1.]); LEFT = np.array([1, 0, 0.])
    # Relink sides after B: NR right (-X) = Relink -X chain (_007.., _00e.., _1xx fingers, weapon socket _400 on _009)
    SIDE = {'R': dict(up='_007', fo='_008', ha='_009', th='_00e', ca='_00f', ft='_010', toe='_011', fg='1'),
            'L': dict(up='_00b', fo='_00c', ha='_00d', th='_012', ca='_013', ft='_014', toe='_015', fg='2')}
    FING = [('00', '01', '02'), ('11', '12', '13'), ('21', '22', '23'), ('31', '32', '33'), ('41', '42', '43')]
    MAP = {}
    def add(nb, pb, prim, sec): MAP[nb] = (pb, prim, sec)
    for s, d in SIDE.items():
        add(f'{s}_Thigh', d['th'], (f'{s}_Thigh', f'{s}_Calf', d['th'], d['ca']), FWD)
        add(f'{s}_Calf', d['ca'], (f'{s}_Calf', f'{s}_Foot', d['ca'], d['ft']), FWD)
        add(f'{s}_Foot', d['ft'], (f'{s}_Foot', f'{s}_Toe0', d['ft'], d['toe']), LEFT)
        add(f'{s}_Toe0', d['toe'], None, None)
        add(f'{s}_Clavicle', '_003', None, None)          # no clavicle in Relink: ride with the chest
        add(f'{s}_UpperArm', d['up'], (f'{s}_UpperArm', f'{s}_Forearm', d['up'], d['fo']), FWD)
        add(f'{s}_Forearm', d['fo'], (f'{s}_Forearm', f'{s}_Hand', d['fo'], d['ha']), FWD)
        palm = ('palm', s)
        add(f'{s}_Hand', d['ha'], (f'{s}_Hand', f'{s}_Finger2', d['ha'], f"_{d['fg']}21"), palm)
        for k, segs_src in enumerate(FING):
            segs = [f'{s}_Finger{k}', f'{s}_Finger{k}1', f'{s}_Finger{k}2']
            psegs = [f"_{d['fg']}{x}" for x in segs_src]
            for j in range(3):
                prim = (segs[j], segs[j + 1], psegs[j], psegs[j + 1]) if j < 2 else None
                add(segs[j], psegs[j], prim, palm)
    add('Pelvis', '_000', ('Pelvis', 'Spine2', '_000', '_003'), ('R_Thigh', 'L_Thigh', '_00e', '_012'))
    clav = ('R_UpperArm', 'L_UpperArm', '_007', '_00b')
    add('Spine', '_001', ('Spine', 'Spine2', '_001', '_003'), clav)
    add('Spine1', '_002', ('Spine1', 'Neck', '_002', '_004'), clav)
    add('Spine2', '_003', ('Spine2', 'Neck', '_003', '_004'), clav)
    add('Neck', '_004', ('Neck', 'Head', '_004', '_005'), clav)
    add('Head', '_005', None, None)

    def sec_vecs(sec):
        if isinstance(sec, np.ndarray): return sec, sec
        if sec[0] == 'palm':
            s = sec[1]; fg = SIDE[s]['fg']
            return npos(f'{s}_Finger1') - npos(f'{s}_Finger4'), ppos(f'_{fg}11') - ppos(f'_{fg}41')
        a, b, c, d = sec
        return npos(b) - npos(a), ppos(d) - ppos(c)

    A = {}
    order = [nn[i] for i in range(len(nn)) if nn[i] in MAP]
    for nb in order:
        pb, prim, sec = MAP[nb]
        if prim is None:
            A[nb] = A[nn[npar[N[nb]]]]; continue
        a, b, c, d = prim
        sn, sp = sec_vecs(sec)
        Fn = frame(npos(b) - npos(a), sn); Fp = frame(ppos(d) - ppos(c), sp)
        A[nb] = Fp @ Fn.T
        if nb.endswith('_Foot'): A[nb] = np.eye(3)
    angles = {nb: round(float(np.degrees(Rot.from_matrix(A[nb]).magnitude())), 1) for nb in order}

    F = pose.shape[0]; fps = meta['fps']
    def prot(fi, b): return ortho(pose[fi, P[b]][:3, :3])
    def pws(fi, b): return B @ pose[fi, P[b]][:3, 3]
    scale = npos('Pelvis')[1] / ppos('_000')[1]

    def rot_between(a, b):
        a = a / np.linalg.norm(a); b = b / np.linalg.norm(b)
        v = np.cross(a, b); c = float(a @ b)
        if np.linalg.norm(v) < 1e-9: return np.eye(3)
        return Rot.from_rotvec(v / np.linalg.norm(v) * np.arccos(np.clip(c, -1, 1))).as_matrix()

    def fk(G):
        T = [None] * len(nn)
        for i in range(len(nn)):
            p = npar[i]
            T[i] = ref_t[i].copy() if p < 0 else T[p] + G[p] @ ref_t[i]
        return T

    def two_bone(G, T, a, b, c, target, w):
        if w <= 0: return
        ia, ib, ic = N[a], N[b], N[c]
        pa, pb, pc = T[ia], T[ib], T[ic]
        l1 = np.linalg.norm(pb - pa); l2 = np.linalg.norm(pc - pb)
        tgt = pc + (target - pc) * w
        d = np.clip(np.linalg.norm(tgt - pa), abs(l1 - l2) + 1e-4, l1 + l2 - 1e-4)
        u = (tgt - pa) / np.linalg.norm(tgt - pa)
        k = (pb - pa) - u * ((pb - pa) @ u)
        if np.linalg.norm(k) < 1e-6: k = np.cross(u, [1, 0, 0])
        k /= np.linalg.norm(k)
        ca = (l1 * l1 + d * d - l2 * l2) / (2 * l1 * d)
        nb = pa + l1 * (ca * u + np.sqrt(max(0.0, 1 - ca * ca)) * k)
        nc = pa + u * d
        R1 = rot_between(pb - pa, nb - pa)
        keep_c = G[ic].copy()
        G[ia] = R1 @ G[ia]; G[ib] = R1 @ G[ib]
        R2 = rot_between(R1 @ (pc - pb), nc - nb)
        G[ib] = R2 @ G[ib]
        G[ic] = keep_c

    frames_rot = np.zeros((F, len(nn), 3, 3)); frames_t = np.zeros((F, len(nn), 3))
    motion = []; ikw = []
    p0 = pws(0, '_000')
    tipL = np.array(meta['bladeTip']); midL = np.array(meta['bladeMid'])
    blade = []
    for fi in range(F):
        Mw = weap[fi]
        tip = B @ (Mw @ np.append(tipL, 1))[:3]; mid = B @ (Mw @ np.append(midL, 1))[:3]
        v = tip - mid; blade.append(v / np.linalg.norm(v))
    blade = np.array(blade)
    R, L = SIDE['R'], SIDE['L']
    for fi in range(F):
        G = [None] * len(nn)
        pel = pws(fi, '_000')
        for i, name in enumerate(nn):
            p = npar[i]
            if name in MAP:
                pb = MAP[name][0]
                D = B @ prot(fi, pb) @ prot_rest[pb].T @ B
                G[i] = D @ A[name] @ Gr[i]
            else:
                G[i] = (G[p] if p >= 0 else np.eye(3)) @ ref_rot[i]
        ref_t[N['RootPos']] = np.array([0, 0, 0.])
        T = fk(G)
        rp = N['RootPos']; mp = npar[rp]
        ref_t[rp] = G[mp].T @ (np.array([0, pel[1] * scale, 0]) - T[mp])
        iw = N['R_Weapon']
        for nm in ('L_Weapon', 'R_Weapon'):
            j = N[nm]; G[j] = G[npar[j]] @ ref_rot[j]
        G[iw] = rot_between(G[iw] @ np.array([0, 1, 0.]), blade[fi]) @ G[iw]
        T = fk(G)
        for s, d in SIDE.items():
            th = T[N[f'{s}_Thigh']]
            off = (pws(fi, d['ft']) - pws(fi, d['th'])) * scale
            tgt = th + off; tgt[1] = pws(fi, d['ft'])[1] * scale
            toe_nr = tgt[1] + (G[N[f'{s}_Foot']] @ ref_t[N[f'{s}_Toe0']])[1]
            toe_src = max(pws(fi, d['toe'])[1] * scale, 0.0)
            if toe_nr < toe_src: tgt[1] += toe_src - toe_nr
            two_bone(G, T, f'{s}_Thigh', f'{s}_Calf', f'{s}_Foot', tgt, 1.0)
            T = fk(G)
        dp = np.linalg.norm(pws(fi, L['ha']) - pws(fi, R['ha']))
        w = float(np.clip((0.45 - dp) / 0.2, 0, 1)); ikw.append(w)
        tgt = T[N['R_Hand']] + (pws(fi, L['ha']) - pws(fi, R['ha'])) * scale
        two_bone(G, T, 'L_UpperArm', 'L_Forearm', 'L_Hand', tgt, w)
        T = fk(G)
        frames_rot[fi] = np.array(G); frames_t[fi] = np.array(T)
        dm = (pel - p0) * scale * TRAVEL
        motion.append([float(dm[0]), 0.0, float(dm[2]), 0.0])

    locals_ = np.zeros((F, len(nn), 10))
    for fi in range(F):
        G = frames_rot[fi]; T = frames_t[fi]
        for i in range(len(nn)):
            p = npar[i]
            if p < 0: lr, lt = G[i], T[i]
            else: lr, lt = G[p].T @ G[i], G[p].T @ (T[i] - T[p])
            locals_[fi, i] = [*lt, *Rot.from_matrix(lr).as_quat(), 1, 1, 1]
    np.save(OUT / 'locals.npy', locals_)
    np.save(OUT / 'G.npy', frames_rot); np.save(OUT / 'T.npy', frames_t)
    json.dump(dict(scale=scale, travel=TRAVEL, alignDeg=angles, motion=motion, fps=fps, frames=F, duration=(F - 1) / fps,
                   leftHandIkWeight=ikw, clips=meta['clips']), open(OUT / 'retarget.json', 'w'), indent=1)

    diag = {}
    rw = frames_rot[:, N['R_Weapon']]
    dots = np.einsum('fij,j,fi->f', rw, np.array([0, 1, 0.]), blade)
    diag['weapon+y_vs_blade_min'] = round(float(dots.min()), 4)
    for s, d in SIDE.items():
        nrh = frames_t[:, N[f'{s}_Foot'], 1]; srh = np.array([pws(fi, d['ft'])[1] * scale for fi in range(F)])
        diag[f'{s}_footHeightErr'] = [round(float((nrh - srh).min()), 3), round(float((nrh - srh).max()), 3)]
        diag[f'{s}_toeMinY'] = round(float(frames_t[:, N[f'{s}_Toe0'], 1].min()), 3)
    dn = np.linalg.norm(frames_t[:, N['L_Hand']] - frames_t[:, N['R_Hand']], axis=1)
    dsrc = np.array([np.linalg.norm(pws(fi, L['ha']) - pws(fi, R['ha'])) * scale for fi in range(F)])
    diag['handDist_nr_minus_src'] = [round(float((dn - dsrc).min()), 3), round(float((dn - dsrc).max()), 3)]
    diag['motionEnd'] = motion[-1]
    diag['scale'] = round(scale, 4)
    json.dump(dict(diag=diag, alignDeg=angles), open(OUT / 'diag.json', 'w'), indent=1)
    return diag
