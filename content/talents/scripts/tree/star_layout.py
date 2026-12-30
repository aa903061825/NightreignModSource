"""Star layout for each hero. each branch grows straight out from the middle along
its own axis (绝招 up, 技艺 right, 能力 down, 出击 left) as a tidy tree: its levels step out along the axis, the leaves
spread across it in the old clockwise order, the far-off-axis ones pulled back so every branch ends on a soft arc.
Nodes under one form share their spot (only one form shows). A node with two parents sits a level past them, between.
Writes yongye_tree_star.h (kStarXY, kStarBox, kStarTitle) and a quick PNG to judge the shape.
usage: py -3.11 star_layout.py [--png out.png] [--hero 9]"""
import math
import re
import sys
import os
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
import tree_read  # noqa: E402

frm, slots, defs, outer = tree_read.load()
T = (tree_read.SRC / 'yongye_tree.h').read_bytes().decode('utf-8').replace('\r\n', '\n')
form_need = [int(v) for v in re.search(r'kFormNeed\[kSlotTotal\] = \{([^}]*)\}', T).group(1).replace('\n', '').split(',')]
ult_root = [int(v) for v in re.search(r'kUltRoot\[kHeroCount\] = \{([^}]*)\}', T).group(1).split(',')]
form_root = [int(v) for v in re.search(r'kFormRoot\[kHeroCount\] = \{([^}]*)\}', T).group(1).split(',')]
# of different 绝招／能力 share a spot too (执行者 only has such nodes)
ult_need = [int(v) for v in re.search(r'kUltNeed\[kSlotTotal\] = \{([^}]*)\}', T).group(1).replace('\n', '').split(',')]
pass_need = [int(v) for v in re.search(r'kPassNeed\[kSlotTotal\] = \{([^}]*)\}', T).group(1).replace('\n', '').split(',')]
NH = len(frm) - 1


def apart(i, j):   # i and j never show together
    return any(m[i] and m[j] and not m[i] & m[j] for m in (form_need, ult_need, pass_need))


def share_pick(gs):   # v15: a lone sibling joins an earlier spot whose nodes all belong to another 绝招／能力
    out = []   # v26b: a spot is a list of lanes (each a list of nodes shown together)
    for g in gs:
        tgt = None
        k0 = g[0][0]
        if len(g) == 1 and len(g[0]) == 1 and (ult_need[k0] or pass_need[k0]):
            tgt = next((G for G in out if all((ult_need[k] or pass_need[k]) and apart(k0, k) for L in G for k in L)), None)
        if tgt is None:
            out.append([list(L) for L in g])
        else:
            tgt.append([k0])
    return out
AXIS = [0.0, math.pi / 2, math.pi, 3 * math.pi / 2]   # arm → axis (0 = up, clockwise): 绝招 up, 技艺 right, 能力 down, 出击 left
# along the axis: where each level sits (map units from the middle). The side branches have room to reach further.
ROOT = {'h': 172, 'v': 150}       # the branch's first node from the middle (the emblem is 60 round)
TRUNK = {'h': 118, 'v': 100}      # a lone child (a trunk) straight on
STEP = {'h': 140, 'v': 116}       # a node to its children's arc
LEAF_OUT = 84                     # how far past the arc a child's own cluster reaches (for the room it needs)
SPREAD = {'h': (2.2, 1.75), 'v': (2.9, 1.9)}   # the widest arc (radians) at a branch's first fork / further out
PAD = {'h': 16, 'v': 20}          # between two leaves
JOIN = 96                         # a two-parent node past its parents
BOOST = 1.22 * .85                # nodes show 1.22x at the starting zoom (NodeBoost), drawn .85 in 星脉
FLOW = .45                        # how far an edge's ends lean toward the branch's axis
LEAN = {'h': .5, 'v': .2}          # past the first fork, how far a node's children lean toward the axis
STEM = (.4, 64)                   # a fork's stem: this part of the way to its nearest child, at most
SQUASH = (.8, 1.25)              # up / down branches: along, across


def size(i):
    return base_size(i) * BOOST


def base_size(i):
    d = defs[i]
    h = next(k for k in range(NH) if frm[k] <= i < frm[k + 1])
    root = not slots[i]['par']
    if i == ult_root[h]:
        return 80
    if i == form_root[h]:
        return 72
    if d['flags'] & 8:
        return 72 if root else 58
    if (d['flags'] & 2) or root:
        return 66
    if d['flags'] & 4:
        return 62
    if d['choice']:
        return 54
    return 48


def old_angle(i):
    return math.atan2(slots[i]['x'], -slots[i]['y'])


def wrap(a):
    return (a + math.pi) % (2 * math.pi) - math.pi


def lay_hero(h):
    """balloon tree per branch: a node's children spread on an arc in front of it (as wide as their clusters need, up to
    a cap; past the cap the arc moves further out), each child growing on in its own direction"""
    ids = list(range(frm[h], frm[h + 1]))
    kids = {i: [] for i in ids}
    joins = [i for i in ids if len(slots[i]['par']) > 1]
    for i in ids:
        if slots[i]['par'] and i not in joins:
            kids[slots[i]['par'][0]].append(i)
    pos, dirs = {}, {}

    def groups_of(n, order):
        ks = sorted(kids[n], key=order)
        gs, fg = [], None
        for k in ks:
            m = form_need[k]
            if m and all(not (m & form_need[j]) for j in ks if j != k and form_need[j]):
                if fg is None:
                    fg = []
                    gs.append(fg)
                fg.append(k)
            else:
                gs.append([k])
        return gs

    for root in [i for i in ids if not slots[i]['par']]:
        arm = slots[root]['arm']
        o = 'h' if arm in (1, 3) else 'v'
        ref = old_angle(root)
        order = lambda i: wrap(old_angle(i) - ref)  # noqa: E731

        def width(n):   # across its growth: a leaf its size, else its children's cluster
            gs = groups_of(n, order)
            if not gs:
                return size(n) + PAD[o]
            ws = [max(width(k) for k in g) for g in gs]
            if len(gs) == 1:
                return max(size(n) + PAD[o], ws[0])
            r = STEP[o]
            span = min(sum(ws) / (r + LEAF_OUT), SPREAD[o][1])
            return max(size(n) + PAD[o], 2 * r * math.sin(span / 2) + max(ws))

        def place(n, p, ang, lv):
            pos[n], dirs[n] = p, ang
            gs = groups_of(n, order)
            if not gs:
                return
            ws = [max(width(k) for k in g) for g in gs]
            cap = SPREAD[o][0] if lv == 0 else SPREAD[o][1]
            r = STEP[o] if len(gs) > 1 or lv > 0 else TRUNK[o]
            if lv == 0 and len(gs) == 1:
                r = TRUNK[o]
            ext = [LEAF_OUT if any(kids[k] for k in g) else 0 for g in gs]   # a cluster reaches past the arc, a leaf not
            ang_of = lambda rr: [w / (rr + e) for w, e in zip(ws, ext)]  # noqa: E731
            while sum(ang_of(r)) > cap:
                r += 4
            angs = ang_of(r)
            if lv > 0:   # lean toward the branch's axis
                th = AXIS[arm]
                ang = math.atan2(LEAN[o] * math.sin(th) + (1 - LEAN[o]) * math.sin(ang), LEAN[o] * math.cos(th) + (1 - LEAN[o]) * math.cos(ang))
            a0 = ang - sum(angs) / 2
            for g, da in zip(gs, angs):
                a = a0 + da / 2
                a0 += da
                for k in g:
                    place(k, (p[0] + r * math.sin(a), p[1] - r * math.cos(a)), a, lv + 1 if len(gs) > 1 or lv > 0 else 0)

        th = AXIS[arm]
        place(root, (ROOT[o] * math.sin(th), -ROOT[o] * math.cos(th)), th, 0)
    for j in joins:   # a level past its parents, between them
        ps = [p for p in slots[j]['par'] if p in pos]
        if not ps:
            continue
        mx = sum(pos[p][0] for p in ps) / len(ps)
        my = sum(pos[p][1] for p in ps) / len(ps)
        a = math.atan2(sum(math.sin(dirs[p]) for p in ps), sum(math.cos(dirs[p]) for p in ps))
        pos[j], dirs[j] = (mx + JOIN * math.sin(a), my - JOIN * math.cos(a)), a
    for i in dirs:   # the edges' end directions lean toward the branch's axis: the branch flows one way
        th = AXIS[slots[i]['arm']]
        x = FLOW * math.sin(th) + (1 - FLOW) * math.sin(dirs[i])
        y = FLOW * math.cos(th) + (1 - FLOW) * math.cos(dirs[i])
        dirs[i] = math.atan2(x, y)
    # the up / down branches: flatter and wider (the screen is wide), past their first node
    for i in pos:
        arm = slots[i]['arm']
        if arm in (0, 2):
            x, y = pos[i]
            s = -1 if arm == 0 else 1
            d, d0 = abs(y), ROOT['v'] + TRUNK['v']
            pos[i] = (x * SQUASH[1], s * (d0 + (d - d0) * SQUASH[0]) if d > d0 else y)
    fork = {}
    for n in pos:
        ks = [k for k in kids[n] if k in pos]
        if len(ks) >= 2:
            fork[n] = min(STEM[0] * min(math.dist(pos[n], pos[k]) for k in ks), STEM[1])
    return pos, dirs, fork


# ---- r65i vines
V_ROOT = {'h': 150, 'v': 122}       # the branch's first node from the middle
V_TRUNK = {'h': 104, 'v': 86}       # a lone child (a trunk) straight on
V_HEAD = {'h': 128, 'v': 70}        # the first fork to its heads, along the axis
V_SPAN = {'h': 500, 'v': 600}       # the heads' spread across the axis (at least V_GAP apart)
V_GAP = 132
V_STEP = {'h': 64, 'v': 58}         # along a vine, one child to the next
V_SIDE = 38                         # a child off its vine
V_LEAN = {'h': .45, 'v': .75}       # a vine leans away from the axis by this much at the outermost head
V_ARC = {'h': 60, 'v': 24}          # outer heads sit this much nearer the middle (the arms curve)


def lay_vine(h):
    ids = list(range(frm[h], frm[h + 1]))
    kids = {i: [] for i in ids}
    joins = [i for i in ids if len(slots[i]['par']) > 1]
    for i in ids:
        if slots[i]['par'] and i not in joins:
            kids[slots[i]['par'][0]].append(i)
    pos, dirs, width = {}, {}, {}

    def unit(a):
        return (math.sin(a), -math.cos(a))

    def depth_of(n):   # how many steps its own descendants run on
        return 0 if not kids[n] else 1 + max(depth_of(k) for k in kids[n])

    def vine(n, a, side, w):   # n is placed; its children step out along direction a
        ks = sorted(kids[n], key=lambda k: (depth_of(k), wrap(old_angle(k) - a)))   # deeper ones last: they carry on
        u = unit(a)
        v = (-u[1], u[0])
        # siblings that only show under different forms share a step
        steps, used = [], set()
        for k in ks:
            if k in used:
                continue
            grp = [k] + [j for j in ks if j != k and j not in used and form_need[k] and form_need[j] and not form_need[k] & form_need[j]]
            used.update(grp)
            steps.append(grp)
        for si, grp in enumerate(steps):
            last = si == len(steps) - 1
            s = 0 if (last and len(steps) > 1 and len(steps) % 2 == 1) or len(steps) == 1 else (side if si % 2 == 0 else -side)
            for k in grp:
                d = V_STEP[o] * (si + 1)
                pos[k] = (pos[n][0] + u[0] * d + v[0] * V_SIDE * s, pos[n][1] + u[1] * d + v[1] * V_SIDE * s)
                dirs[k] = a
                width[k] = w
                vine(k, a, s or side, max(.7, w - .1))

    for root in [i for i in ids if not slots[i]['par']]:
        arm = slots[root]['arm']
        o = 'h' if arm in (1, 3) else 'v'
        th = AXIS[arm]
        u = unit(th)
        v = (-u[1], u[0])
        pos[root], dirs[root], width[root] = (u[0] * V_ROOT[o], u[1] * V_ROOT[o]), th, 1.6
        n, d = root, V_ROOT[o]
        while len(kids[n]) == 1 and kids[kids[n][0]]:   # the trunk
            n = kids[n][0]
            d += V_TRUNK[o]
            pos[n], dirs[n], width[n] = (u[0] * d, u[1] * d), th, 1.5
        heads = sorted(kids[n], key=lambda k: wrap(old_angle(k) - th))
        # form-only heads share a slot
        slots_, used = [], set()
        for k in heads:
            if k in used:
                continue
            grp = [k] + [j for j in heads if j != k and j not in used and form_need[k] and form_need[j] and not form_need[k] & form_need[j]]
            used.update(grp)
            slots_.append(grp)
        m = len(slots_)
        span = max(V_SPAN[o], (m - 1) * V_GAP) if m > 1 else 0
        for si, grp in enumerate(slots_):
            f = (si / (m - 1) - .5) * 2 if m > 1 else 0   # -1 .. 1 across
            b = f * span / 2
            dd = d + V_HEAD[o] - V_ARC[o] * f * f
            a = th + math.atan2(V_LEAN[o] * f, 1)   # leaning out on its side
            for k in grp:
                pos[k] = (u[0] * dd + v[0] * b, u[1] * dd + v[1] * b)
                dirs[k], width[k] = a, 1.25
                vine(k, a, 1 if f >= 0 else -1, 1.0)
    for j in joins:   # past its parents, between them
        ps = [q for q in slots[j]['par'] if q in pos]
        if not ps:
            continue
        mx = sum(pos[q][0] for q in ps) / len(ps)
        my = sum(pos[q][1] for q in ps) / len(ps)
        a = math.atan2(sum(math.sin(dirs[q]) for q in ps), sum(math.cos(dirs[q]) for q in ps))
        u = unit(a)
        pos[j], dirs[j], width[j] = (mx + u[0] * V_STEP['h'], my + u[1] * V_STEP['h']), a, .8
    for i in ids:
        width.setdefault(i, 1.0)
    return pos, dirs, {}, width


# ---- r65i2 vines in sectors
S_ROOT = 128             # the branch's first node from the middle
S_TRUNK = 92             # a lone child (a trunk) straight on
S_HEAD = 104             # the first fork to its heads
S_STEP = 60              # along a vine, one child to the next
S_SIDE = 34              # a child off its vine
S_STRETCH = (1.32, .84)  # the whole map: wider, flatter


def lay_sector(h):
    ids = list(range(frm[h], frm[h + 1]))
    kids = {i: [] for i in ids}
    joins = [i for i in ids if len(slots[i]['par']) > 1]
    for i in ids:
        if slots[i]['par'] and i not in joins:
            kids[slots[i]['par'][0]].append(i)
    pos, dirs, width = {}, {}, {}

    def unit(a):
        return (math.sin(a), -math.cos(a))

    def desc(n):
        return sum(1 + desc(k) for k in kids[n])

    def depth_of(n):
        return 0 if not kids[n] else 1 + max(depth_of(k) for k in kids[n])

    def groups(ns):   # nodes that only show under different forms share a place
        out, used = [], set()
        for k in ns:
            if k in used:
                continue
            g = [k] + [j for j in ns if j != k and j not in used and form_need[k] and form_need[j] and not form_need[k] & form_need[j]]
            used.update(g)
            out.append(g)
        return out

    info = {}
    for root in [i for i in ids if not slots[i]['par']]:
        arm = slots[root]['arm']
        chain, n = [root], root
        while len(kids[n]) == 1 and kids[kids[n][0]]:
            n = kids[n][0]
            chain.append(n)
        th = AXIS[arm]
        hs = groups(sorted(kids[n], key=lambda k: wrap(old_angle(k) - th)))
        wts = [1 + .35 * max(desc(k) for k in g) for g in hs]
        info[arm] = dict(root=root, chain=chain, heads=hs, wts=wts, w=sum(wts) or 1)
    arms = sorted(info)
    for arm in arms:
        I = info[arm]
        half = math.pi / 2
        for nb in arms:
            if nb == arm:
                continue
            gap = abs(wrap(AXIS[nb] - AXIS[arm]))
            half = min(half, gap * I['w'] / (I['w'] + info[nb]['w']) * .9)
        if len(arms) == 1:
            half = math.pi * .6
        th = AXIS[arm]
        u = unit(th)
        r = S_ROOT
        for ci, n in enumerate(I['chain']):
            if ci:
                r += S_TRUNK
            pos[n], dirs[n], width[n] = (u[0] * r, u[1] * r), th, 1.6
        rh = r + S_HEAD
        acc = 0.0
        for g, wt in zip(I['heads'], I['wts']):
            f = (acc + wt / 2) / I['w']
            acc += wt
            a = th - half + 2 * half * f if len(I['heads']) > 1 else th
            ua = unit(a)
            for k in g:
                pos[k], dirs[k], width[k] = (ua[0] * rh, ua[1] * rh), a, 1.25
                vine(k, a, 1 if wrap(a - th) >= 0 else -1, kids, pos, dirs, width, depth_of, groups)
    for j in joins:
        ps = [q for q in slots[j]['par'] if q in pos]
        if not ps:
            continue
        mx = sum(pos[q][0] for q in ps) / len(ps)
        my = sum(pos[q][1] for q in ps) / len(ps)
        a = math.atan2(mx, -my)   # straight out from the middle
        u = unit(a)
        pos[j], dirs[j], width[j] = (mx + u[0] * S_STEP, my + u[1] * S_STEP), a, .8
    sx, sy = S_STRETCH
    for i in pos:
        pos[i] = (pos[i][0] * sx, pos[i][1] * sy)
        dirs[i] = math.atan2(math.sin(dirs[i]) * sx, math.cos(dirs[i]) * sy)
    for i in ids:
        width.setdefault(i, 1.0)
    return pos, dirs, {}, width


def vine(n, a, side, kids, pos, dirs, width, depth_of, groups):   # n placed; its children step out along a
    steps = groups(sorted(kids[n], key=lambda k: (depth_of(k), wrap(old_angle(k) - a))))
    u = (math.sin(a), -math.cos(a))
    v = (-u[1], u[0])
    for si, g in enumerate(steps):
        s = 0 if len(steps) == 1 else (side if si % 2 == 0 else -side)
        for k in g:
            d = S_STEP * (si + 1)
            pos[k] = (pos[n][0] + u[0] * d + v[0] * S_SIDE * s, pos[n][1] + u[1] * d + v[1] * S_SIDE * s)
            dirs[k], width[k] = a, max(.75, width[n] - .15)
            vine(k, a, s or side, kids, pos, dirs, width, depth_of, groups)


# ---- r65j organic tree
OP = dict(root_h=168, root_v=146, trunk_h=118, trunk_v=90, step0_h=176, step0_v=150, step_h=150, step_v=118,
          ext=96, cap0_h=2.5, cap0_v=3.1, cap_h=1.9, cap_v=1.7, pad=30, lean_h=.4, lean_v=.8, bend=.72, maxdev=.9,
          sq_along=.6, sq_across=1.65, h_along=1.12, h_across=.88, sx=1.0, sy=1.0, bend0=.4, join=84, along_r=.8, along_l=1.15, up_along=.85, lean_up=.6)


# along the axis under it instead of running sideways past the fan's ends (送葬者 has no such node: unchanged)
def lay_organic(h):
    ids = list(range(frm[h], frm[h + 1]))
    kids = {i: [] for i in ids}
    joins = [i for i in ids if len(slots[i]['par']) > 1]
    for i in ids:
        if slots[i]['par'] and i not in joins:
            kids[slots[i]['par'][0]].append(i)
    pos, fan = {}, {}

    def groups_of(n, order):
        ks = sorted(kids[n], key=order)
        for j in joins:   # a join's two parents side by side (its arcs then cross nothing)
            ps = [q for q in slots[j]['par'] if q in ks]
            if len(ps) == 2:
                ks.remove(ps[1])
                ks.insert(ks.index(ps[0]) + 1, ps[1])
        # one form are one lane spread across the spot (猩红's 血海 溅血 放血 where 玻璃's 琉璃之躯 is), not a spot each
        masks = {form_need[k] for k in ks if form_need[k]}
        own = {m for m in masks if all(not (m & q) for q in masks if q != m)}   # a form no other sibling's mask touches
        gs, fg = [], None
        for k in ks:
            m = form_need[k]
            if m in own and len(own) > 1:
                if fg is None:
                    fg = {}
                    gs.append(fg)
                fg.setdefault(m, []).append(k)
            elif m in own:   # one form only: its nodes are plain siblings
                gs.append({m: [k]})
            else:
                gs.append({0: [k]})
        return share_pick([list(g.values()) for g in gs])

    for root in [i for i in ids if not slots[i]['par']]:
        arm = slots[root]['arm']
        o = 'h' if arm in (1, 3) else 'v'
        ref = old_angle(root)
        order = lambda i: wrap(old_angle(i) - ref)  # noqa: E731
        th = AXIS[arm]

        def width(n):
            gs = groups_of(n, order)
            if not gs:
                return size(n) + OP['pad']
            ws = [max(sum(width(k) for k in L) for L in g) for g in gs]
            if len(gs) == 1 and all(len(L) == 1 for L in gs[0]):
                return max(size(n) + OP['pad'], ws[0])
            r = OP['step_' + o]
            span = min(sum(ws) / (r + OP['ext']), OP['cap_' + o])
            return max(size(n) + OP['pad'], 2 * r * math.sin(span / 2) + max(ws))

        def place(n, p, ang, lv):
            pos[n] = p
            gs = groups_of(n, order)
            if not gs:
                return
            if lv > 0:
                ln = OP['lean_up'] if arm == 0 and ult_need[n] else OP['lean_' + o]
                ang = math.atan2(ln * math.sin(th) + (1 - ln) * math.sin(ang), ln * math.cos(th) + (1 - ln) * math.cos(ang))
            fan[n] = ang
            lone = len(gs) == 1 and all(len(L) == 1 for L in gs[0])
            if lone and lv == 0:
                r, cap = OP['trunk_' + o], 1
            else:
                r, cap = (OP['step0_' + o], OP['cap0_' + o]) if lv == 0 else (OP['step_' + o], OP['cap_' + o])
            # a cluster reaches past the arc, a leaf not (per spot, as before lanes)
            ext = {k: OP['ext'] if any(kids[j] for M in g for j in M) else 0 for g in gs for L in g for k in L}
            one = lambda k, rr: width(k) / (rr + ext[k])  # noqa: E731
            ang_of = lambda rr: [max(sum(one(k, rr) for k in L) for L in g) for g in gs]  # noqa: E731
            if lone:   # a lone child: straight on, a step
                r = OP['trunk_' + o] if lv == 0 else OP['step_' + o] * .85
                angs = [0.0]
            else:
                while sum(ang_of(r)) > cap:
                    r += 4
                angs = ang_of(r)
            a0 = ang - sum(angs) / 2
            for g, da in zip(gs, angs):
                mid = a0 + da / 2
                a0 += da
                for L in g:   # v26b: each lane spreads over the spot from its near edge (r19: a smaller form's room is at the far end)
                    la = sum(one(k, r) for k in L) if not lone else 0.0
                    b0 = mid - da / 2 if any(len(M) > 1 for M in g) and not lone else mid - la / 2
                    for k in L:
                        a = b0 + (one(k, r) / 2 if not lone else 0.0)
                        b0 += one(k, r) if not lone else 0.0
                        place(k, (p[0] + r * math.sin(a), p[1] - r * math.cos(a)), a, lv if lone and lv == 0 else lv + 1)

        place(root, (OP['root_' + o] * math.sin(th), -OP['root_' + o] * math.cos(th)), th, 0)
    # up / down: flatter and wider past the trunk; then the whole map
    for i in pos:
        arm = slots[i]['arm']
        x, y = pos[i]
        if arm in (0, 2):
            s = -1 if arm == 0 else 1
            d, d0 = abs(y), OP['root_v'] + OP['trunk_v']
            x, y = x * OP['sq_across'], (s * (d0 + (d - d0) * OP['sq_along'] * (OP['up_along'] if arm == 0 else 1)) if d > d0 else y)
        else:
            s = 1 if arm == 1 else -1
            d, d0 = abs(x), OP['root_h'] + OP['trunk_h']
            x, y = (s * (d0 + (d - d0) * OP['h_along'] * OP['along_r' if arm == 1 else 'along_l']) if d > d0 else x), y * OP['h_across']
        pos[i] = (x * OP['sx'], y * OP['sy'])
    for j in joins:
        ps = [q for q in slots[j]['par'] if q in pos]
        if not ps:
            continue
        mx = sum(pos[q][0] for q in ps) / len(ps)
        my = sum(pos[q][1] for q in ps) / len(ps)
        a = math.atan2(mx, -my)
        pos[j] = (mx + OP['join'] * math.sin(a), my - OP['join'] * math.cos(a))
    return pos, kids, joins


def headings(h, pos, kids, joins):
    """the arrival heading of each node's edge: an arc leaving the parent BEND of the way from the parent's heading
    toward the child (at most MAXDEV off it), arriving mirrored about the chord"""
    ids = list(range(frm[h], frm[h + 1]))
    head, wid = {}, {}

    def chord(a, b):
        return math.atan2(pos[b][0] - pos[a][0], -(pos[b][1] - pos[a][1]))

    def go(n, trunk, lv=0):   # off the trunk (root and lone children up to the first fork) the arcs flow more
        for k in kids[n]:
            c = chord(n, k)
            dv = max(-OP['maxdev'], min(OP['maxdev'], wrap(c - head[n])))
            t0 = c - dv + (OP['bend0'] if trunk else OP['bend']) * dv
            head[k] = wrap(2 * c - t0)
            wid[k] = 1.5 if trunk and len(kids[n]) == 1 else 1.25 if trunk else 1.0 if lv < 2 else .85   # thinner outward
            go(k, trunk and len(kids[n]) == 1, 0 if trunk else lv + 1)
    for r in [i for i in ids if not slots[i]['par']]:
        head[r] = math.atan2(pos[r][0], -pos[r][1])
        go(r, True)
    for j in joins:
        cs = [chord(q, j) for q in slots[j]['par'] if q in pos]
        head[j] = math.atan2(sum(math.sin(c) for c in cs), sum(math.cos(c) for c in cs))
        wid[j] = .85
        go(j, False, 2)
    for i in ids:
        head.setdefault(i, math.atan2(pos[i][0], -pos[i][1]) if i in pos else 0)
    return head, wid


def relax(pos):   # nudge apart what still sits too close (roots stay)
    ids = sorted(pos)
    for _ in range(60):
        moved = False
        for a_i, i in enumerate(ids):
            for j in ids[a_i + 1:]:
                if apart(i, j):
                    continue
                need = (size(i) + size(j)) / 2 + 8
                dx, dy = pos[j][0] - pos[i][0], pos[j][1] - pos[i][1]
                d = math.hypot(dx, dy) or 1
                if d >= need:
                    continue
                fi, fj = (1 if slots[i]['par'] else 0), (1 if slots[j]['par'] else 0)
                if not fi + fj:
                    continue
                push = (need - d) / (fi + fj)
                pos[i] = (pos[i][0] - dx / d * push * fi, pos[i][1] - dy / d * push * fi)
                pos[j] = (pos[j][0] + dx / d * push * fj, pos[j][1] + dy / d * push * fj)
                moved = True
        if not moved:
            break


def check(h, pos):
    ids = sorted(pos)
    bad = []
    for a_i, i in enumerate(ids):
        for j in ids[a_i + 1:]:
            if apart(i, j):
                continue
            d = math.dist(pos[i], pos[j])
            if d < (size(i) + size(j)) / 2 + 6:
                bad.append((round(d), defs[i]['name'], defs[j]['name']))
    return bad


def main():
    args = sys.argv[1:]
    for a in args:
        if '=' in a and a.split('=')[0] in OP:
            OP[a.split('=')[0]] = float(a.split('=')[1])
    png = Path(args[args.index('--png') + 1]) if '--png' in args else None
    hero = int(args[args.index('--hero') + 1]) if '--hero' in args else 9
    allpos, alldir, allfork, allw = {}, {}, {}, {}
    for h in range(NH):
        if '--balloon' in args:
            p, dr, fk = lay_hero(h)
            wd = {}
            relax(p)
        else:
            p, kd, jn = lay_organic(h)
            relax(p)
            (dr, wd), fk = headings(h, p, kd, jn), {}
        allw.update(wd)
        allfork.update(fk)
        alldir.update(dr)
        bad = check(h, p)
        if bad:
            print(f'hero {h}: {len(bad)} too close, e.g.', bad[:5])
        allpos.update(p)
    # per hero: the half size of the nodes' box round the middle, and where each branch's title goes
    box, titles = [], []
    for h in range(NH):
        ids = range(frm[h], frm[h + 1])
        box.append((min(allpos[i][0] - size(i) / 2 for i in ids), min(allpos[i][1] - size(i) / 2 for i in ids),
                    max(allpos[i][0] + size(i) / 2 for i in ids), max(allpos[i][1] + size(i) / 2 for i in ids)))
        tt = []
        for arm in range(4):
            mine = [i for i in ids if slots[i]['arm'] == arm]
            if not mine:
                tt.append((0.0, 0.0))
                continue
            th = AXIS[arm]
            u = (math.sin(th), -math.cos(th))
            # r66: a node on the axis of a side branch has its name past it, along the axis (追踪者 钩爪储备 under the 技艺 title)
            perp = lambda i: abs(allpos[i][0] * u[1] - allpos[i][1] * u[0])  # noqa: E731
            label = lambda i: 14 * len(defs[i]['name']) + 14 if arm in (1, 3) and perp(i) < size(i) else 0  # noqa: E731
            reach = max(allpos[i][0] * u[0] + allpos[i][1] * u[1] + size(i) / 2 + label(i) for i in mine)
            tt.append((u[0] * (reach + 26), u[1] * (reach + 26)))
        titles.append(tt)
    f = lambda v: f'{v:.1f}f'  # noqa: E731
    lines = ['// Generated by scripts/tree/star_layout.py - do not edit.',
             '// r65h 星脉: every slot\'s spot when the branches grow straight out (绝招 up, 技艺 right, 能力 down, 出击 left);',
             '// kStarDir: the heading (0 = up, clockwise) its edge arrives along; the edge is an arc, leaving its parent at',
             '// the mirror angle about the chord. kStarW: that edge\'s width. kStarBox: the box round a hero\'s nodes;',
             '// kStarTitle: where each branch\'s title starts.',
             '#pragma once', '', 'namespace yongye {', '',
             # v6: a short array still compiles (zero-filled), and every later hero's nodes then sat on the wrong spots
             f'static_assert(kSlotTotal == {len(slots)}, "yongye_tree_star.h is stale: rerun scripts/tree/star_layout.py");',
             'inline constexpr float kStarXY[kSlotTotal][2] = {']
    lines += ['    ' + ', '.join('{' + f(allpos[i][0]) + ', ' + f(allpos[i][1]) + '}' for i in range(k, min(k + 6, len(slots)))) + ','
              for k in range(0, len(slots), 6)]
    lines[-1] = lines[-1].rstrip(',')
    lines += ['};', 'inline constexpr float kStarDir[kSlotTotal] = {']
    lines += ['    ' + ', '.join(f(alldir[i]) for i in range(k, min(k + 12, len(slots)))) + ',' for k in range(0, len(slots), 12)]
    lines[-1] = lines[-1].rstrip(',')
    lines += ['};', 'inline constexpr float kStarW[kSlotTotal] = {   // the width of the edges into it (the vine thins outward)']
    lines += ['    ' + ', '.join(f(allw.get(i, 1)) for i in range(k, min(k + 12, len(slots)))) + ',' for k in range(0, len(slots), 12)]
    lines[-1] = lines[-1].rstrip(',')
    lines += ['};', 'inline constexpr float kStarBox[kHeroCount][4] = {' + ', '.join('{' + ', '.join(f(v) for v in bx) + '}' for bx in box) + '};',
              'inline constexpr float kStarTitle[kHeroCount][kBranchCount][2] = {']
    lines += ['    {' + ', '.join('{' + f(x) + ', ' + f(y) + '}' for x, y in tt) + '},' for tt in titles]
    lines[-1] = lines[-1].rstrip(',')
    lines += ['};', '', '}   // namespace yongye', '']
    (tree_read.SRC / 'yongye_tree_star.h').write_bytes('\r\n'.join(lines).encode('utf-8'))
    print('box 9', [round(v) for v in box[9]])
    if png:
        draw_png(png, hero, allpos, alldir, box[hero], titles[hero], allfork, allw)


def draw_png(path, h, pos, dirs, box, tt, fork, wid=None):
    """roughly as the game draws 星脉: fitted like TreeBounds / ZoomFit, coloured glowing curves, ringed nodes"""
    from PIL import ImageFilter
    x0, y0, x1, y1 = box
    if tt[0][1] < 0: y0 = min(y0, tt[0][1] - 44)
    if tt[1][0] > 0: x1 = max(x1, tt[1][0] + 210)
    if tt[2][1] > 0: y1 = max(y1, tt[2][1] + 44)
    if tt[3][0] < 0: x0 = min(x0, tt[3][0] - 210)
    z = min(min(824 / (y1 - y0), 1800 / (x1 - x0)), 1.1)
    W, H = 1920, 1080
    ox, oy = 960 - (x0 + x1) / 2 * z, 584 - (y0 + y1) / 2 * z
    P = lambda i: (ox + pos[i][0] * z, oy + pos[i][1] * z)  # noqa: E731
    tint = [(232, 194, 124), (138, 180, 240), (178, 150, 242), (142, 208, 164)]
    view = [int(v) for v in sys.argv[sys.argv.index('--view') + 1].split(',')] if '--view' in sys.argv else [0, 0, 0]
    ids = [i for i in range(frm[h], frm[h + 1])
           if all(not m[i] or m[i] >> b & 1 for m, b in zip((form_need, ult_need, pass_need), view))]   # v15: --view form,ult,pass
    line = Image.new('RGBA', (W, H), (0, 0, 0, 0))
    dl = ImageDraw.Draw(line)

    def curve(p0, p1, a0, a1, r0, r1):
        u0, u1 = (math.sin(a0), -math.cos(a0)), (math.sin(a1), -math.cos(a1))
        k = math.dist(p0, p1) * .42
        c0 = (p0[0] + u0[0] * k, p0[1] + u0[1] * k)
        c1 = (p1[0] - u1[0] * k, p1[1] - u1[1] * k)
        pts = []
        for q in range(41):
            s = q / 40
            m = 1 - s
            pt = (m ** 3 * p0[0] + 3 * m * m * s * c0[0] + 3 * m * s * s * c1[0] + s ** 3 * p1[0],
                  m ** 3 * p0[1] + 3 * m * m * s * c0[1] + 3 * m * s * s * c1[1] + s ** 3 * p1[1])
            if math.dist(pt, p0) >= r0 and math.dist(pt, p1) >= r1:
                pts.append(pt)
        return pts
    hub = (ox, oy)
    for i in ids:
        for p in (slots[i]['par'] or [None]):
            if p is not None and p not in ids:
                continue
            a = hub if p is None else P(p)
            r0 = 64 * z if p is None else size(p) * z * .5
            if p is not None and fork.get(p):   # from the fork; the stem once per parent
                u = (math.sin(dirs[p]), -math.cos(dirs[p]))
                f = (a[0] + u[0] * fork[p] * z, a[1] + u[1] * fork[p] * z)
                dl.line([(a[0] + u[0] * r0, a[1] + u[1] * r0), f], fill=tint[slots[i]['arm']] + (200,), width=2)
                a, r0 = f, 0
            b = P(i)
            if p is None:
                a0 = dirs[i]
            elif '--balloon' not in sys.argv:
                a0 = 2 * math.atan2(b[0] - a[0], -(b[1] - a[1])) - dirs[i]
            else:
                a0 = dirs[p]
            pts = curve(a, b, a0, dirs[i], r0, size(i) * z * .5)
            if len(pts) > 1:
                dl.line(pts, fill=tint[slots[i]['arm']] + (200,), width=max(1, round(2 * (wid or {}).get(i, 1))))
    glow = line.filter(ImageFilter.GaussianBlur(5))
    im = Image.new('RGBA', (W, H), (7, 7, 16, 255))
    im.alpha_composite(glow)
    im.alpha_composite(glow)
    im.alpha_composite(line)
    dr = ImageDraw.Draw(im)
    font = ImageFont.truetype(str(Path(os.environ['WINDIR']) / 'Fonts/msyh.ttc'), 15)
    r = 60 * z
    dr.ellipse((hub[0] - r, hub[1] - r, hub[0] + r, hub[1] + r), fill=(10, 10, 22), outline=(230, 230, 250), width=2)
    for i in ids:
        x, y = P(i)
        r = size(i) * z * .5 * .86
        c = tint[slots[i]['arm']]
        dr.ellipse((x - r, y - r, x + r, y + r), fill=(12, 12, 24), outline=c, width=2)
        for k in range(4):
            a = k * math.pi / 2 + math.pi / 4
            dr.ellipse((x + math.cos(a) * r - 1.5, y + math.sin(a) * r - 1.5, x + math.cos(a) * r + 1.5, y + math.sin(a) * r + 1.5), fill=(240, 240, 255))
        if not slots[i]['par'] or len([k for k in ids if slots[k]['par'] and slots[k]['par'][0] == i]) >= 2:
            dr.text((x, y + r + 4), defs[i]['name'], fill=(210, 210, 228), font=font, anchor='mt')
    for k, (tx, ty) in enumerate(tt):
        if tx or ty:
            dr.text((ox + tx * z, oy + ty * z), ['绝招', '技艺', '能力', '出击'][k], fill=tint[k], font=font,
                    anchor=['ms', 'lm', 'mt', 'rm'][k])
    dr.rectangle((60, 172, 1860, 996), outline=(50, 50, 80))
    im.convert('RGB').save(path)


if __name__ == '__main__':
    main()
