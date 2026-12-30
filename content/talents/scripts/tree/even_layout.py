"""Evenly spaced talent branches.
Each branch grows out of the middle along its axis (绝招 up, 技艺 right, 能力 down, 出击 left). A node with several children
holds them on an arc round itself, evenly spaced (a spot of lanes that never show together counts once), centred on the
way it grows; a lone child goes straight on. No squash afterwards, no random nudges: every fan is a true arc. Where
two parts would touch (or a line would run over a node), the fan they part at opens wider and the arm is laid again.
The game draws every edge as one straight line from the parent's frame to the child's (yongye_ui gStarLines).
usage: py -3.14 -I even_layout.py [--nowrite] [--sketch out.png] [NAME=value ...]"""
import math
import os
import sys
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
_argv, sys.argv = sys.argv, [sys.argv[0]]
import star_layout as S  # noqa: E402
sys.argv = _argv
from PIL import Image, ImageDraw, ImageFont  # noqa: E402

frm, slots, defs, NH = S.frm, S.slots, S.defs, S.NH
AXIS, size, apart, wrap = S.AXIS, S.size, S.apart, S.wrap
P = dict(root_h=168, root_v=146,     # the branch's first node from the middle
         chain_h=118, chain_v=100,   # a lone child straight on
         fan0_h=150, fan0_v=128,     # a fan's radius round the branch's first node
         fan_h=118, fan_v=104,       # round a node further out
         cap0_h=2.2, cap0_v=2.7,     # the widest a fan may open (radians): at the first node / further out
         cap_h=2.3, cap_v=2.0,
         gap=30,                     # between two neighbours on an arc (past their frames)
         clear=14, line_clear=8,     # what counts as touching: node to node / a line past a node
         grow=1.07,                  # a fan that parts two touching parts opens this much more per round
         sym=.95, sym_r=190, sym_leaf=130, sym_lean=-.15)   # r3b 出击: its branches at ±SYM off the axis, SYM_R out (leaves SYM_LEAF), their fans leaning out SYM_LEAN


def u(a):
    return (math.sin(a), -math.cos(a))


# r2 orbits (the even fans above still had any radius and any angle - read as computed): a fan's radius is one of a
# few rings, its children sit on a 7.5° grid, a fan further out leans toward its branch's axis. Two parts touching: the
# fan they part at steps wider on the grid, then out to the next ring.
DEG = math.pi / 180
O = dict(root_h=172, root_v=150, chain_h=112, chain_v=100, gap=24, grid=7.5,
         cap0_h=150, cap0_v=170, cap_h=150, cap_v=150, lean=.5, clear=12, line_clear=8)
RINGS = [118, 150, 185, 225, 270, 320]


def lay_orbit(h):
    ids = list(range(frm[h], frm[h + 1]))
    kids = {i: [] for i in ids}
    joins = [i for i in ids if len(slots[i]['par']) > 1]
    for i in ids:
        if slots[i]['par'] and i not in joins:
            kids[slots[i]['par'][0]].append(i)
    G = O['grid'] * DEG
    snap = lambda a: round(a / G) * G  # noqa: E731

    def groups_of(n, order):
        ks = sorted(kids[n], key=order)
        masks = {S.form_need[k] for k in ks if S.form_need[k]}
        own = {m for m in masks if all(not (m & q) for q in masks if q != m)}
        gs, fg = [], None
        for k in ks:
            m = S.form_need[k]
            if m in own and len(own) > 1:
                if fg is None:
                    fg = {}
                    gs.append(fg)
                fg.setdefault(m, []).append(k)
            elif m in own:
                gs.append({m: [k]})
            else:
                gs.append({0: [k]})
        return S.share_pick([list(g.values()) for g in gs])

    pos = {}
    ring, wide, chainx = {}, {}, {}

    def place_arm(root):
        arm = slots[root]['arm']
        o = 'h' if arm in (1, 3) else 'v'
        th = AXIS[arm]
        ref = S.old_angle(root)
        order = lambda i: wrap(S.old_angle(i) - ref)  # noqa: E731

        def fan(n, d, depth):
            spots = groups_of(n, order)
            if not spots:
                return
            if len(spots) == 1 and len(spots[0]) == 1 and len(spots[0][0]) == 1:   # a lone child: straight on
                k = spots[0][0][0]
                L = O['chain_' + o] * (1 + .2 * chainx.get(n, 0))
                pos[k] = (pos[n][0] + L * u(d)[0], pos[n][1] + L * u(d)[1])
                fan(k, d, depth)
                return
            n_sl = sum(max(len(L) for L in g) for g in spots)
            need = max(size(k) for g in spots for L in g for k in L) + O['gap']
            cap = O[('cap0_' if depth == 0 else 'cap_') + o] * DEG
            r, step = RINGS[-1], cap / max(1, n_sl - 1)
            for ri in range(ring.get(n, 0), len(RINGS)):
                st = math.ceil(need / RINGS[ri] / G - 1e-9) * G + wide.get(n, 0) * G
                if (n_sl - 1) * st <= cap + 1e-6:
                    r, step = RINGS[ri], st
                    break
            c = snap(d if depth == 0 else d + O['lean'] * wrap(th - d))
            j = 0
            for g in spots:
                w = max(len(L) for L in g)
                for L in g:   # each lane centred in its spot
                    for q, k in enumerate(L):
                        a = c + (j + (w - len(L)) / 2 + q - (n_sl - 1) / 2) * step
                        pos[k] = (pos[n][0] + r * u(a)[0], pos[n][1] + r * u(a)[1])
                        fan(k, a, depth + 1)
                j += w

        R = O['root_' + o]
        pos[root] = (R * u(th)[0], R * u(th)[1])
        fan(root, th, 0)

    def anc(i):
        out = [i]
        while slots[out[-1]]['par'] and out[-1] not in joins:
            out.append(slots[out[-1]]['par'][0])
        return out

    def seg_d(p, a, b):
        dx, dy = b[0] - a[0], b[1] - a[1]
        L2 = dx * dx + dy * dy or 1
        t = max(0, min(1, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / L2))
        return math.hypot(p[0] - a[0] - t * dx, p[1] - a[1] - t * dy)

    def first_hit(ms):
        for x in ms:
            for y in ms:
                if x < y and not apart(x, y) and math.dist(pos[x], pos[y]) < (size(x) + size(y)) / 2 + O['clear']:
                    return x, y
        for k in ms:
            if not slots[k]['par'] or k in joins:
                continue
            p = slots[k]['par'][0]
            for m in ms:
                if m not in (k, p) and not apart(m, k) and seg_d(pos[m], pos[p], pos[k]) < size(m) / 2 + O['line_clear']:
                    return k, m
        return None

    for root in [i for i in ids if not slots[i]['par']]:
        arm = slots[root]['arm']
        for _ in range(80):
            for i in [i for i in pos if slots[i]['arm'] == arm]:
                del pos[i]
            place_arm(root)
            hit = first_hit([i for i in pos if slots[i]['arm'] == arm])
            if not hit:
                break
            A, B = anc(hit[0]), anc(hit[1])
            F = next((q for q in A if q in B), root)
            if len(kids[F]) == 1:
                chainx[F] = chainx.get(F, 0) + 1
            else:   # a step wider while it still fits under the cap, else the next ring
                wide[F] = wide.get(F, 0) + 1
                if wide[F] > 3:
                    wide[F] = 0
                    ring[F] = ring.get(F, 0) + 1
    for j in joins:
        ps = [q for q in slots[j]['par'] if q in pos]
        if ps:
            mx, my = sum(pos[q][0] for q in ps) / len(ps), sum(pos[q][1] for q in ps) / len(ps)
            a = math.atan2(mx, -my)
            pos[j] = (mx + 96 * u(a)[0], my + 96 * u(a)[1])
    return pos, kids, joins


def lay(h):
    ids = list(range(frm[h], frm[h + 1]))
    kids = {i: [] for i in ids}
    joins = [i for i in ids if len(slots[i]['par']) > 1]
    for i in ids:
        if slots[i]['par'] and i not in joins:
            kids[slots[i]['par'][0]].append(i)

    def groups_of(n, order):   # as lay_organic: a spot is a list of lanes (each the nodes shown together)
        ks = sorted(kids[n], key=order)
        br = [k for k in ks if kids[k]]
        if not slots[n]['par'] and slots[n]['arm'] == 3 and len(br) == 2:   # r3: 出击's leaves between its two branches
            ks = [br[0]] + [k for k in ks if not kids[k]] + [br[1]]
        masks = {S.form_need[k] for k in ks if S.form_need[k]}
        own = {m for m in masks if all(not (m & q) for q in masks if q != m)}
        gs, fg = [], None
        for k in ks:
            m = S.form_need[k]
            if m in own and len(own) > 1:
                if fg is None:
                    fg = {}
                    gs.append(fg)
                fg.setdefault(m, []).append(k)
            elif m in own:
                gs.append({m: [k]})
            else:
                gs.append({0: [k]})
        return S.share_pick([list(g.values()) for g in gs])

    pos, ray, owner = {}, {}, {}
    scale = {}

    def place_arm(root):
        arm = slots[root]['arm']
        o = 'h' if arm in (1, 3) else 'v'
        th = AXIS[arm]
        ref = S.old_angle(root)
        order = lambda i: wrap(S.old_angle(i) - ref)  # noqa: E731

        def lone(spots):
            return len(spots) == 1 and len(spots[0]) == 1 and len(spots[0][0]) == 1

        def geom(n, depth):   # a fan's spots, their widths along the arc and its radius (the room its children's own fans need)
            spots = groups_of(n, order)
            ws = [max(sum(width(k, depth + 1) for k in L) for L in g) for g in spots]
            span = sum(ws) - (ws[0] + ws[-1]) / 2   # first centre to last, along the arc
            r = P[('fan0_' if depth == 0 else 'fan_') + o]
            r = max(r, span / P[('cap0_' if depth == 0 else 'cap_') + o])
            return spots, ws, r, span / r

        def width(n, depth):   # across its way: itself, or the chord its fan spans
            spots = groups_of(n, order)
            own = size(n) + P['gap']
            if not spots:
                return own
            if lone(spots):
                return max(own, width(spots[0][0][0], depth))
            _, ws, r, ang = geom(n, depth)
            return max(own, 2 * r * math.sin(min(ang, math.pi) / 2) + max(ws))

        def fan(n, d, depth):
            spots = groups_of(n, order)
            if not spots:
                return
            k0 = scale.get(n, 1)
            if lone(spots):   # a lone child: straight on
                k = spots[0][0][0]
                L = P['chain_' + o] * k0
                pos[k] = (pos[n][0] + L * u(d)[0], pos[n][1] + L * u(d)[1])
                ray[k] = d
                fan(k, d, depth)
                return
            spots, ws, r, _ = geom(n, depth)
            if depth == 0 and arm == 3 and len(spots) >= 3 and P['sym'] > 0:   # r3b: 出击 mirrored - its two branches at ±SYM, the rest even between
                al = P['sym'] * min(k0, 1.25)
                r = P['sym_r'] * k0
                for q, g in enumerate(spots):
                    a = d - al + 2 * al * q / (len(spots) - 1)
                    for L in g:
                        for k in L:
                            rr = r if kids[k] else P['sym_leaf'] * k0
                            pos[k] = (pos[n][0] + rr * u(a)[0], pos[n][1] + rr * u(a)[1])
                            ray[k] = a
                            fan(k, a + (P['sym_lean'] if a > d else -P['sym_lean'] if a < d else 0), depth + 1)
                return
            ws = [w * k0 for w in ws]   # opened wider: the arc and its radius both, so it keeps its angle
            r *= k0
            s = -sum(ws) / 2
            for g, w in zip(spots, ws):
                for L in g:   # each lane centred in its spot
                    lw = sum(width(k, depth + 1) for k in L) * k0
                    t = s + (w - lw) / 2
                    for k in L:
                        t += width(k, depth + 1) * k0 / 2
                        a = d + t / r
                        pos[k] = (pos[n][0] + r * u(a)[0], pos[n][1] + r * u(a)[1])
                        ray[k] = a
                        fan(k, a, depth + 1)
                        t += width(k, depth + 1) * k0 / 2
                s += w

        R = P['root_' + o]
        pos[root] = (R * u(th)[0], R * u(th)[1])
        ray[root] = th
        fan(root, th, 0)

    def anc(i):   # i and its parents up to the root
        out = [i]
        while slots[out[-1]]['par'] and out[-1] not in joins:
            out.append(slots[out[-1]]['par'][0])
        return out

    def seg_d(p, a, b):
        ax, ay, bx, by = a[0], a[1], b[0], b[1]
        dx, dy = bx - ax, by - ay
        L2 = dx * dx + dy * dy or 1
        t = max(0, min(1, ((p[0] - ax) * dx + (p[1] - ay) * dy) / L2))
        return math.hypot(p[0] - ax - t * dx, p[1] - ay - t * dy)

    roots = [i for i in ids if not slots[i]['par']]
    for root in roots:
        mine = lambda: [i for i in pos if slots[i]['arm'] == slots[root]['arm']]  # noqa: E731
        for _ in range(60):
            for i in [i for i in pos if slots[i]['arm'] == slots[root]['arm']]:
                del pos[i]
            place_arm(root)
            hit = None
            ms = mine()
            for x in ms:
                for y in ms:
                    if x >= y or apart(x, y):
                        continue
                    if math.dist(pos[x], pos[y]) < (size(x) + size(y)) / 2 + P['clear']:
                        hit = (x, y)
                        break
                if hit:
                    break
            if not hit:   # a line over a node
                for k in ms:
                    if not slots[k]['par'] or k in joins:
                        continue
                    p = slots[k]['par'][0]
                    for m in ms:
                        if m in (k, p) or apart(m, k):
                            continue
                        if seg_d(pos[m], pos[p], pos[k]) < size(m) / 2 + P['line_clear']:
                            hit = (k, m)
                            break
                    if hit:
                        break
            if not hit:
                break
            A, B = anc(hit[0]), anc(hit[1])
            common = next((q for q in A if q in B), root)
            scale[common] = scale.get(common, 1) * P['grow']
    for j in joins:   # a node with two parents: past them, between
        ps = [q for q in slots[j]['par'] if q in pos]
        if ps:
            mx, my = sum(pos[q][0] for q in ps) / len(ps), sum(pos[q][1] for q in ps) / len(ps)
            a = math.atan2(mx, -my)
            pos[j], ray[j] = (mx + 96 * u(a)[0], my + 96 * u(a)[1]), a
    return pos, kids, joins


# r3 rows: each branch a tidy tree in tiers square to its axis (绝招 / 能力: rows, 技艺 / 出击: columns), every node on
# a lattice - tiers STEP apart, neighbours PITCH apart, a parent centred over its children. A long run of leaves under one
# node folds into two staggered tiers (ZIG or more). Lines straight, parent to child.
RW = dict(root_h=176, root_v=150, step_h=118, step_v=104, pitch_h=74, pitch_v=92, zig=5, zig_max=8, zig_out=.55, sib=1.0, arc_r=380, arc_gap=66)   # over ZIG_MAX the outer tier's lines run through the inner nodes: one arc


def lay_rows(h):
    ids = list(range(frm[h], frm[h + 1]))
    kids = {i: [] for i in ids}
    joins = [i for i in ids if len(slots[i]['par']) > 1]
    for i in ids:
        if slots[i]['par'] and i not in joins:
            kids[slots[i]['par'][0]].append(i)
    pos = {}
    for root in [i for i in ids if not slots[i]['par']]:
        arm = slots[root]['arm']
        o = 'h' if arm in (1, 3) else 'v'
        th = AXIS[arm]
        U, V = u(th), u(th + math.pi / 2)
        ref = S.old_angle(root)
        order = lambda i: wrap(S.old_angle(i) - ref)  # noqa: E731
        pitch, step = RW['pitch_' + o], RW['step_' + o]
        tier, across = {}, {}

        def spots_of(n):   # lanes that never show together share slots
            ks = sorted(kids[n], key=order)
            out, used = [], set()
            for k in ks:
                if k in used:
                    continue
                g = [k]
                for j in ks:   # pairwise never together
                    if j not in used and j not in g and all(apart(j, q) for q in g):
                        g.append(j)
                used.update(g)
                out.append(g)
            return out

        nxt = [0.0]

        def tidy(n, t):   # leaves take the next free slots; a parent sits over the middle of its children
            tier[n] = t
            sp = spots_of(n)
            if not sp:
                across[n] = nxt[0]
                nxt[0] += 1
                return
            leaves = [g for g in sp if all(not kids[k] for k in g)]
            if len(sp) > RW['zig_max'] and len(leaves) == len(sp):   # one arc round their node, as 出击's fans: every name has the free side to itself
                m = (len(sp) - 1) / 2
                half = RW['arc_r'] * math.sin(m * RW['arc_gap'] / RW['arc_r']) / pitch
                across[n] = nxt[0] + half
                masks = {S.form_need[k] for g in sp for k in g if S.form_need[k]} or {0}
                at = {}
                for fm in masks:   # each form spreads its own nodes over the whole arc
                    seen = [k for g in sp for k in g if not S.form_need[k] or S.form_need[k] & fm]
                    gap = 2 * m * RW['arc_gap'] / RW['arc_r'] / max(1, len(seen) - 1)
                    for q, k in enumerate(seen):
                        r, a = RW['arc_r'], (q - (len(seen) - 1) / 2) * gap
                        assert k not in at or math.dist(at[k], (r, a)) < 1e-6, 'a node both forms show must keep its spot'
                        at[k] = r, a
                for k, (r, a) in at.items():
                    tier[k] = t + r * math.cos(a) / step
                    across[k] = across[n] + r * math.sin(a) / pitch
                nxt[0] += 2 * half + 1
                return
            if len(sp) >= RW['zig'] and len(leaves) == len(sp):   # a long run of leaves: two staggered tiers, half a slot apart
                a0 = nxt[0]
                for q, g in enumerate(sp):
                    for k in g:
                        tier[k] = t + 1 + (RW['zig_out'] if q % 2 else 0)
                        across[k] = a0 + q * .5
                nxt[0] = a0 + (len(sp) - 1) * .5 + 1
                across[n] = a0 + (len(sp) - 1) * .25
                return
            firsts = []
            for g in sp:
                for k in g:
                    keep = nxt[0]
                    tidy(k, t + 1)
                    if k != g[-1]:
                        nxt[0] = keep   # the other lanes over the same slots
                firsts.append(across[g[0]])
            across[n] = (firsts[0] + firsts[-1]) / 2

        tidy(root, 0)
        c = across[root]
        for n in tier:
            d = RW['root_' + o] + tier[n] * step
            a = (across[n] - c) * pitch
            pos[n] = (U[0] * d + V[0] * a, U[1] * d + V[1] * a)
    for j in joins:
        ps = [q for q in slots[j]['par'] if q in pos]
        if ps:
            mx, my = sum(pos[q][0] for q in ps) / len(ps), sum(pos[q][1] for q in ps) / len(ps)
            a = math.atan2(mx, -my)
            pos[j] = (mx + 96 * u(a)[0], my + 96 * u(a)[1])
    return pos, kids, joins


def cross_hits(h, pos):
    ids = [i for i in range(frm[h], frm[h + 1]) if i in pos]
    out = []
    for a_i, i in enumerate(ids):
        for j in ids[a_i + 1:]:
            if apart(i, j):
                continue
            d = math.dist(pos[i], pos[j])
            if d < (size(i) + size(j)) / 2 + 6:
                out.append((round(d), defs[i]['name'], defs[j]['name']))
    return out


def titles_of(h, pos):
    ids = range(frm[h], frm[h + 1])
    tt = []
    for arm in range(4):
        mine = [i for i in ids if slots[i]['arm'] == arm]
        if not mine:
            tt.append((0.0, 0.0))
            continue
        th = AXIS[arm]
        uu = u(th)
        perp = lambda i: abs(pos[i][0] * uu[1] - pos[i][1] * uu[0])  # noqa: E731
        label = lambda i: 14 * len(defs[i]['name']) + 14 if arm in (1, 3) and perp(i) < size(i) else 0  # noqa: E731
        reach = max(pos[i][0] * uu[0] + pos[i][1] * uu[1] + size(i) / 2 + label(i) for i in mine)
        tt.append((uu[0] * (reach + 26), uu[1] * (reach + 26)))
    return tt


def line_hits(p):   # a line of 出击 over another branch's node, or the other way round
    out = []
    for c in p:
        for q in slots[c]['par']:
            if q not in p:
                continue
            (ax, ay), (bx, by) = p[q], p[c]
            L = (bx - ax) ** 2 + (by - ay) ** 2 or 1
            for n in p:
                if n in (c, q) or (slots[c]['arm'] == 3) == (slots[n]['arm'] == 3) or apart(c, n):
                    continue
                t = max(0, min(1, ((p[n][0] - ax) * (bx - ax) + (p[n][1] - ay) * (by - ay)) / L))
                if math.dist(p[n], (ax + t * (bx - ax), ay + t * (by - ay))) < size(n) / 2 + P['line_clear']:
                    out.append((c, n))
    return out


def main():
    args = sys.argv[1:]
    for a in args:
        if '=' in a and a.split('=')[0] in P:
            P[a.split('=')[0]] = float(a.split('=')[1])
        if '=' in a and a.split('=')[0] in RW:
            RW[a.split('=')[0]] = float(a.split('=')[1])
        if '=' in a and a.split('=')[0] in O:
            O[a.split('=')[0]] = float(a.split('=')[1])
    allpos, alldir, allw, box, titles = {}, {}, {}, [], []
    for h in range(NH):
        if '--fans' in args:
            p, kd, jn = lay(h)
        elif '--orbit' in args:
            p, kd, jn = lay_orbit(h)
        elif '--rows' in args:
            p, kd, jn = lay_rows(h)
        else:   # r3: rows for 绝招 技艺 能力, even fans for 出击
            p, kd, jn = lay_rows(h)
            pf, _, _ = lay(h)
            for i in pf:
                if slots[i]['arm'] == 3:
                    p[i] = pf[i]
            for _ in range(30):
                hit = [(i, j) for i in p for j in p if slots[i]['arm'] == 3 and slots[j]['arm'] != 3 and not apart(i, j)
                       and math.dist(p[i], p[j]) < (size(i) + size(j)) / 2 + 14]
                if not hit:
                    hit = line_hits(p)
                if not hit:
                    break
                for i in p:
                    if slots[i]['arm'] == 3 and slots[i]['par']:
                        p[i] = (p[i][0] - 16, p[i][1])
        bad = cross_hits(h, p)
        if bad:
            print(f'hero {h}: {len(bad)} too close, e.g.', bad[:5])
        dr, wd = S.headings(h, p, kd, jn)
        allpos.update(p)
        alldir.update(dr)
        allw.update(wd)
        ids = range(frm[h], frm[h + 1])
        box.append((min(allpos[i][0] - size(i) / 2 for i in ids), min(allpos[i][1] - size(i) / 2 for i in ids),
                    max(allpos[i][0] + size(i) / 2 for i in ids), max(allpos[i][1] + size(i) / 2 for i in ids)))
        titles.append(titles_of(h, allpos))
    if '--sketch' in args:
        sketch(Path(args[args.index('--sketch') + 1]), allpos, box, titles)
    if '--big' in args:   # --big 4,9 out.png: those heroes at full size
        i = args.index('--big')
        sketch(Path(args[i + 2]), allpos, box, titles, [int(v) for v in args[i + 1].split(',')], 1.0)
    if '--nowrite' in args:
        return
    f = lambda v: f'{v:.1f}f'  # noqa: E731
    lines = ['// Generated by scripts/tree/even_layout.py - do not edit.',
             '// 星脉: every slot\'s spot (绝招 up, 技艺 right, 能力 down, 出击 left), fans as even arcs round their node;',
             '// kStarDir: the heading (0 = up, clockwise) its edge arrives along. kStarW: that edge\'s width.',
             '// kStarBox: the box round a hero\'s nodes; kStarTitle: where each branch\'s title starts.',
             '#pragma once', '', 'namespace yongye {', '',
             f'static_assert(kSlotTotal == {len(slots)}, "yongye_tree_star.h is stale: rerun scripts/tree/even_layout.py");',
             'inline constexpr float kStarXY[kSlotTotal][2] = {']
    lines += ['    ' + ', '.join('{' + f(allpos[i][0]) + ', ' + f(allpos[i][1]) + '}' for i in range(k, min(k + 6, len(slots)))) + ','
              for k in range(0, len(slots), 6)]
    lines[-1] = lines[-1].rstrip(',')
    lines += ['};', 'inline constexpr float kStarDir[kSlotTotal] = {']
    lines += ['    ' + ', '.join(f(alldir[i]) for i in range(k, min(k + 12, len(slots)))) + ',' for k in range(0, len(slots), 12)]
    lines[-1] = lines[-1].rstrip(',')
    lines += ['};', 'inline constexpr float kStarW[kSlotTotal] = {   // the width of the edges into it (thinner outward)']
    lines += ['    ' + ', '.join(f(allw.get(i, 1)) for i in range(k, min(k + 12, len(slots)))) + ',' for k in range(0, len(slots), 12)]
    lines[-1] = lines[-1].rstrip(',')
    lines += ['};', 'inline constexpr float kStarBox[kHeroCount][4] = {' + ', '.join('{' + ', '.join(f(v) for v in bx) + '}' for bx in box) + '};',
              'inline constexpr float kStarTitle[kHeroCount][kBranchCount][2] = {']
    lines += ['    {' + ', '.join('{' + f(x) + ', ' + f(y) + '}' for x, y in tt) + '},' for tt in titles]
    lines[-1] = lines[-1].rstrip(',')
    lines += ['};', '', '}   // namespace yongye', '']
    out = S.tree_read.SRC / 'yongye_tree_star.h'
    out.write_bytes('\r\n'.join(lines).replace('-0.0f', '0.0f').encode('utf-8'))
    print('wrote', out)


def sketch(path, pos, boxes, titles, heroes=None, k=.5):
    """the ten heroes about as the game opens them (TreeBounds / ZoomFit into the map rect), half size: frames, straight
    lines, every name below its node; only the first form / 绝招 / 能力 shown"""
    tint = [(232, 194, 124), (138, 180, 240), (178, 150, 242), (142, 208, 164)]
    heroes = heroes if heroes is not None else list(range(NH))
    W, H = int(1920 * k), int(1080 * k)
    cols = 2 if len(heroes) > 1 else 1
    im = Image.new('RGB', (W * cols, H * ((len(heroes) + cols - 1) // cols)), (6, 6, 14))
    dr = ImageDraw.Draw(im)
    font = ImageFont.truetype(str(Path(os.environ['WINDIR']) / 'Fonts/msyh.ttc'), int(18 * k))
    for n_, h in enumerate(heroes):
        gx, gy = (n_ % cols) * W, (n_ // cols) * H
        ids = [i for i in range(frm[h], frm[h + 1]) if all(not m[i] or m[i] & 1 for m in (S.form_need, S.ult_need, S.pass_need))]
        x0, y0, x1, y1 = boxes[h]
        tt = titles[h]
        if tt[0][1] < 0: y0 = min(y0, tt[0][1] - 44)
        if tt[1][0] > 0: x1 = max(x1, tt[1][0] + 210)
        if tt[2][1] > 0: y1 = max(y1, tt[2][1] + 44)
        if tt[3][0] < 0: x0 = min(x0, tt[3][0] - 210)
        hx, hy = max(-x0, x1), max(-y0, y1)
        z = min(824 / (2 * hy), 1800 / (2 * hx), 1.1) * k
        cx, cy = gx + W / 2, gy + 584 * k
        Q = lambda i: (cx + pos[i][0] * z, cy + pos[i][1] * z)  # noqa: E731
        bz = 1.22 * z
        for i in ids:
            a = (cx, cy) if not slots[i]['par'] else Q(slots[i]['par'][0])
            dr.line([a, Q(i)], fill=tuple(int(c * .6) for c in tint[slots[i]['arm']]), width=1)
        r = 60 * z
        dr.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(12, 12, 26), outline=(220, 220, 240))
        for i in ids:
            x, y = Q(i)
            rr = size(i) * bz * .5 * (.86 if (defs[i]['choice'] or defs[i]['flags'] & 6 or not slots[i]['par']) else 1.06)
            c = tint[slots[i]['arm']]
            if defs[i]['choice'] or defs[i]['flags'] & 6 or not slots[i]['par']:
                dr.ellipse((x - rr, y - rr, x + rr, y + rr), fill=(12, 12, 24), outline=c)
            else:
                dr.polygon([(x, y - rr), (x + rr, y), (x, y + rr), (x - rr, y)], fill=(12, 12, 24), outline=c)
            dr.text((x, y + rr + 2), defs[i]['name'], fill=(170, 170, 190), font=font, anchor='mt')
        for b, (tx, ty) in enumerate(tt):
            if tx or ty:
                dr.text((cx + tx * z, cy + ty * z), ['绝招', '技艺', '能力', '出击'][b], fill=tint[b], font=font, anchor=['ms', 'lm', 'mt', 'rm'][b])
        dr.text((gx + 8, gy + 6), f'{h}  z={z / k:.2f}', fill=(160, 160, 190), font=font)
        dr.rectangle((gx + 60 * k, gy + 172 * k, gx + 1860 * k, gy + 996 * k), outline=(40, 40, 64))
    im.save(path)


if __name__ == '__main__':
    main()
