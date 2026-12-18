import math
import re
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import tree_v11_content as tc            # noqa: E402
from icon_pick import ATLASES, BASE, atlas    # noqa: E402

BRANCHES = ['绝招', '技艺', '能力', '出击', '普攻']

# geometry (map units; zoom 1 = one unit per virtual pixel)
GEO = {
    'fan': dict(gap_arm=60),
    'hero': dict(gap_arm=60),
}


# ------------------------------------------------------------------ icons
HAVE = set()
for _a in ATLASES:
    HAVE |= set(atlas(_a))
HAVE |= {q.stem for q in (BASE / 'port-icons').glob('MENU_*.png')}
PREFIX = {'M': 'MenuIcon_', 'P': 'PropertyIcon_', 'S': 'StatusIcon_'}


def check_icon(tok, where):
    if tok is None:
        raise SystemExit(f'no icon: {where}')
    if re.fullmatch(r'[TUEW]\d?(~[a-z])?', tok):
        return tok
    if re.fullmatch(r'C\d{5}', tok):   # a generated talent glyph (art-icons/cut, slice_icons.py)
        if not (Path(__file__).resolve().parents[2] / 'art-icons/cut' / f'{tok}.png').exists():
            raise SystemExit(f'bad icon {tok}: {where}')
        return tok
    if re.fullmatch(r'I\d{5}', tok):   # the game's item icon (weapons, 战技, spells: SB_ItemIcon_*, icon_pick)
        from icon_pick import sprite
        try:
            sprite('ItemIcon_' + tok[1:])
        except KeyError:
            raise SystemExit(f'bad icon {tok}: {where}')
        return tok
    m = re.fullmatch(r'([MPS])(\d{5})(~[a-z])?', tok)
    if not m or 'MENU_' + PREFIX[m.group(1)] + m.group(2) not in HAVE:
        raise SystemExit(f'bad icon {tok}: {where}')
    return tok


KEYWORD_ICONS = [  # first hit wins; for hero nodes written without an icon
    (('出血', '血焰', '血雾', '血之'), 'M40132'), (('腐败',), 'M40131'), (('中毒', '毒雾', '毒爆'), 'M40130'),
    (('冻伤', '寒气'), 'M40134'), (('催眠', '睡眠'), 'M40135'), (('发狂',), 'M40136'), (('火焰', '火属性', '火海', '燃', '黑焰'), 'M40122'),
    (('雷',), 'M40123'), (('魔力',), 'M40121'), (('圣属性', '圣光'), 'M40124'), (('隐身', '身影', '残影', '影子'), 'S20029'),
    (('减伤', '减轻', '挡下'), 'M40434'), (('血量',), 'M40333'), (('专注值',), 'P32001'), (('卢恩',), 'M40325'),
    (('箭',), 'S20455'), (('精力',), 'P35005'), (('失去平衡', '强韧', '破防'), 'M40432'), (('道具',), 'M40331'),
]


def guess_icon(n, fallback):
    for words, ic in KEYWORD_ICONS:
        if any(w in n.eff or w in n.name for w in words):
            return ic
    return fallback


# ------------------------------------------------------------------ C++ text
def q(s):
    return '"' + str(s).replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"' if s is not None else 'nullptr'


KIND = {'multi': 'Multi', 'single': 'Single', 'borrow': 'Borrow', 'ult': 'Ult', 'set': 'Set'}   # set


class Emit:
    def __init__(self):
        self.choices, self.choice_ix = [None], {}

    def choice(self, n):
        kind, opts = n.choice
        kind = KIND.get(kind, kind)
        if len(opts) > 64:
            raise SystemExit(f'too many options: {n.name}')
        key = (kind, tuple((o.name, o.eff, o.v, o.src, o.cost, o.icon) for o in opts))
        if key not in self.choice_ix:
            for o in opts:
                check_icon(o.icon, f'{n.name}/{o.name}')
            self.choice_ix[key] = len(self.choices)
            self.choices.append(key)
        return self.choice_ix[key]

    def defn(self, n, fallback='', where='', hero=None):
        flags = [f for f, on in (('kFlagTier', n.tier), ('kFlagAttr', n.attr), ('kFlagKey', n.key), ('kFlagInfo', getattr(n, 'info', False))) if on]
        if n.tier and len(n.v.split(' / ')) != n.ranks and not n.v.startswith('每'):
            raise SystemExit(f'{where}/{n.name}: {n.ranks} levels, values "{n.v}"')
        ch = self.choice(n) if n.choice else 0
        icon = n.icon or guess_icon(n, fallback)
        if hero is not None:   # a pool 绝招's art stays its own hero's in every tree
            icon = tc.hero_icon(icon, hero)
        check_icon(icon, where + '/' + n.name)
        return f'{{{q(n.name)}, {q(n.eff)}, {q(n.v)}, {q(n.src)}, {n.cost}, {n.ranks}, {" | ".join(flags) or 0}, {q(icon)}, {ch}}}'

    def options_text(self):
        out = []
        for i, (kind, opts) in enumerate(self.choices[1:], 1):
            rows = ',\n'.join(f'    {{{q(a)}, {q(b)}, {q(c)}, {q(d)}, {e}, {q(f)}}}' for a, b, c, d, e, f in opts)
            out.append(f'inline constexpr Option kOpt{i}[] = {{\n{rows}}};')
        table = ['    {Pick::None, 0, nullptr}'] + [f'    {{Pick::{k}, {len(o)}, kOpt{i}}}' for i, (k, o) in enumerate(self.choices[1:], 1)]
        return '\n'.join(out) + '\ninline constexpr Choice kChoices[] = {\n' + ',\n'.join(table) + '};'


# ------------------------------------------------------------------ flatten a tree into slots
class Flat:
    """Slots of one tree in walk order. Each: node, pars (slot ids), arm, label (index), excl (set id), depth."""

    def __init__(self, base, excl_base=0):
        self.base, self.slots, self.ids, self.labels, self.sets = base, [], {}, [], []
        self.excl_base = excl_base

    def add(self, n, par, arm, label, excl=0):
        if id(n) in self.ids:   # a merge: one more parent
            s = self.slots[self.ids[id(n)] - self.base]
            if par in s['pars'] or len(s['pars']) >= 3:
                raise SystemExit(f'merge: {n.name}')
            s['pars'].append(par)
            return None
        sid = self.base + len(self.slots)
        self.ids[id(n)] = sid
        depth = 0 if par < 0 else self.slots[par - self.base]['depth'] + 1
        self.slots.append(dict(node=n, pars=[par] if par >= 0 else [], arm=arm, label=label, excl=excl, depth=depth, sid=sid))
        return sid

    def walk(self, n, par, arm, label, excl=0):
        if isinstance(n, tc.Lane):
            self.labels.append(dict(name=n.name, arm=arm, head=None))
            label = len(self.labels) - 1
            sid = self.walk(n.head, par, arm, label, excl)
            self.labels[label]['head'] = sid
            return sid
        sid = self.add(n, par, arm, label, excl)
        if sid is None:
            return self.ids[id(n)]
        for k in n.kids:
            if isinstance(k, tc.X):   # (members may hold sets of their own: keep this one's index)
                si = len(self.sets)
                self.sets.append([])
                g = self.excl_base + si + 1
                for m in k:
                    self.sets[si].append(self.walk(m, sid, arm, label, g))
            else:
                self.walk(k, sid, arm, label)
        return sid

    def slot(self, sid):
        return self.slots[sid - self.base]


def shape(flat):   # what every hero's tree must share
    return [(tuple(s['pars']), s['excl'], s['label'], s['arm'], bool(s['node'].choice), s['node'].key) for s in flat.slots]


# ------------------------------------------------------------------ layout
NODE = dict(attr=66, root=66, key=58, choice=50, plain=44)
STEP = 78          # one level further out inside a group
ITEM = 58          # the items of a list, centre to centre
TRAY = 8           # this many leaves or more go on a tray (lists of items are pickers now)
ROW = 6            # a tray holds rows of up to this many
ROW_STEP = 58
LABEL = 30         # a 流派 / direction title this far past its outermost node
CLEAR = 16         # between nodes of different groups
STEM = 9           # a stem passing a node keeps this clear of it
BUS = 54           # the bus ring this far inside the inner ring of groups
HUB_GAP = 64       # the roots this far inside the bus
R1_MIN = 330       # the inner ring never closer than this: the roots stay clear of the hub (kHub 96)


def size_of(n, root=False):
    return NODE['root'] if root or n.attr else NODE['key'] if n.key else NODE['choice'] if n.choice else NODE['plain']


def label_circles(x, y, chars):   # a title as a row of circles (the text is drawn level, whatever the angle)
    w = 17 * chars + 10
    k = max(1, round((w - 26) / 18) + 1)
    return [(x + (-(w / 2 - 13) + i * (w - 26) / max(k - 1, 1) if k > 1 else x), y, 13) for i in range(k)]


class Layout:
    """Each root's subtrees are cut into groups (a 流派 / direction, a form with its directions, a list of items; trees
    joined by a merge share a group). A group is laid out on its own as a small upright tree (x across, y outward), then
    the groups go round the circle on two rings: stems from the root's bus ring reach the outer ring through the gaps of
    the inner one. Long lists of leaves sit on a tray instead of one edge each."""

    def __init__(self, flat, roots, g, label_chars):
        self.f, self.roots, self.g, self.label_chars = flat, roots, g, label_chars
        self.kids = {s['sid']: [] for s in flat.slots}
        for s in flat.slots:
            if s['pars']:
                self.kids[s['pars'][0]].append(s['sid'])
        self.merge = {s['sid'] for s in flat.slots if len(s['pars']) > 1}
        self.groups = [self.split(r) for r in roots]
        self.local = [[self.lay_group(gr) for gr in grs] for grs in self.groups]
        for grs in self.local:
            for gl in grs:
                self.arrays(gl)
        self.pos, self.bus, self.trays, self.label_at = {}, {}, [], {}

    # ---- structure
    def size(self, sid):
        s = self.f.slot(sid)
        return size_of(s['node'], root=not s['pars'])

    def tree_kids(self, sid):   # children laid out under sid (merges sit between their parents)
        return [k for k in self.kids[sid] if k not in self.merge]

    def leafy(self, sid):
        ks = self.tree_kids(sid)
        return len(ks) >= TRAY and all(not self.kids[k] for k in ks)

    def top(self, sid):
        p = self.f.slot(sid)
        while p['pars'] and p['pars'][0] not in self.roots:
            p = self.f.slot(p['pars'][0])
        return p['sid']

    def split(self, root):
        tops = self.tree_kids(root)
        up = {t: t for t in tops}

        def find(t):
            while up[t] != t:
                t = up[t]
            return t
        for s in self.f.slots:
            if s['sid'] in self.merge:
                ts = [find(self.top(p)) for p in s['pars'] if self.top(p) in up]
                for t in ts[1:]:
                    up[find(t)] = find(ts[0])
        out, seen = [], {}
        for t in tops:
            r = find(t)
            if r not in seen:
                seen[r] = len(out)
                out.append([])
            out[seen[r]].append(t)
        return out

    def rows(self, sid):   # a list's leaves in rows; siblings that shut each other stay on one row
        ks = self.tree_kids(sid)
        atoms = []
        for k in ks:
            e = self.f.slot(k)['excl']
            if e and atoms and self.f.slot(atoms[-1][0])['excl'] == e:
                atoms[-1].append(k)
            else:
                atoms.append([k])
        target = math.ceil(len(ks) / math.ceil(len(ks) / ROW))
        out = [[]]
        for at in atoms:
            n = len(out[-1]) + len(at)
            if out[-1] and n > target and not (len(at) > 1 and n <= target + 2):
                out.append([])
            out[-1] += at
        return out

    # ---- one group, upright
    def lwidth(self, sid):
        ks = self.tree_kids(sid)
        own = self.size(sid) + 20
        if not ks:
            return own
        if self.leafy(sid):
            return max(own, max(len(r) for r in self.rows(sid)) * ITEM + 16)
        return max(own, sum(self.lwidth(k) for k in ks))

    def lplace(self, sid, x, y, P, trays):
        P[sid] = (x, y)
        ks = self.tree_kids(sid)
        if not ks:
            return
        if self.leafy(sid):
            rows = self.rows(sid)
            for ri, row in enumerate(rows):
                for ci, k in enumerate(row):
                    P[k] = (x + (ci - (len(row) - 1) / 2) * ITEM, y + STEP + ri * ROW_STEP)
            half = max(len(r) for r in rows) * ITEM / 2 + 4
            trays.append((sid, x - half, x + half, y + STEP - 34, y + STEP + (len(rows) - 1) * ROW_STEP + 32))
            return
        tot = sum(self.lwidth(k) for k in ks)
        t = x - tot / 2
        dy = STEP + (10 if any(self.f.slot(k)['node'].key for k in ks) else 0)
        for k in ks:
            w = self.lwidth(k)
            self.lplace(k, t + w / 2, y + dy, P, trays)
            t += w

    def lay_group(self, tops):
        P, trays = {}, []
        tot = sum(self.lwidth(t) for t in tops)
        x = -tot / 2
        for t in tops:
            w = self.lwidth(t)
            self.lplace(t, x + w / 2, 0, P, trays)
            x += w
        pending = [s['sid'] for s in self.f.slots if s['sid'] in self.merge and self.top(s['sid']) in tops]
        while pending:
            for sid in list(pending):
                pars = self.f.slot(sid)['pars']
                if all(p in P for p in pars):
                    x = sum(P[p][0] for p in pars) / len(pars)
                    y = max(P[p][1] for p in pars) + STEP + (10 if self.f.slot(sid)['node'].key else 0)
                    while any(math.hypot(P[o][0] - x, P[o][1] - y) < (self.size(o) + self.size(sid)) / 2 + 14 for o in P):
                        y += STEP / 2   # a node of one parent already sits there: go further out
                    self.lplace(sid, x, y, P, trays)
                    pending.remove(sid)
        labels = {}
        for sid in P:
            lab = self.f.slot(sid)['label']
            if lab != 255 and (lab not in labels):
                mem = [m for m in P if self.f.slot(m)['label'] == lab]
                deep = max(P[m][1] for m in mem)   # past the outermost node (the capstone, mostly)
                xs = [P[m][0] for m in mem if P[m][1] > deep - 4]
                y = max(P[m][1] + self.size(m) / 2 for m in mem) + LABEL - 8
                labels[lab] = (sum(xs) / len(xs), y)
        return dict(tops=tops, P=P, trays=trays, labels=labels)

    # ---- round the circle
    def arrays(self, gl):
        P = gl['P']
        sids = list(P)
        gl['N'] = np.array([(P[s][0], P[s][1], self.size(s) / 2) for s in sids])
        lx, ly, ldx = [], [], []
        for lab, (x, y) in gl['labels'].items():
            for cx, _, _ in label_circles(0, 0, self.label_chars[lab]):
                lx.append(x); ly.append(y); ldx.append(cx)
        gl['L'] = np.array([lx, ly, ldx]).reshape(3, -1)
        gl['T'] = np.array([(P[t][0], self.size(t) / 2) for t in gl['tops']])

    def world(self, gl, th, rho):
        """A group's points at angle th (its x = 0), its tops on radius rho: nodes, label circles, stems from the bus."""
        N, L, T = gl['N'], gl['L'], gl['T']
        a, r = th + N[:, 0] / rho, rho + N[:, 1]
        pts = np.stack([r * np.sin(a), -r * np.cos(a), N[:, 2]], 1)
        if L.shape[1]:
            a, r = th + L[0] / rho, rho + L[1]
            lab = np.stack([r * np.sin(a) + L[2], -r * np.cos(a), np.full(L.shape[1], 13.)], 1)
            pts = np.concatenate([pts, lab])
        a = th + T[:, 0] / rho
        r0, r1 = self.rb, rho - T[:, 1]
        stems = np.stack([r0 * np.sin(a), -r0 * np.cos(a), r1 * np.sin(a), -r1 * np.cos(a)], 1)
        return pts, list(map(tuple, stems))

    @staticmethod
    def seg_dist(P, S):   # distances from points P (n, 2) to segments S (m, 4): (n, m)
        if not len(S) or not len(P):
            return np.full((len(P), len(S)), 1e9)
        S = np.asarray(S)
        a, b = S[:, :2], S[:, 2:]
        ab = b - a
        t = ((P[:, None, :] - a[None]) * ab[None]).sum(-1) / np.maximum((ab * ab).sum(-1), 1e-9)[None]
        t = np.clip(t, 0, 1)
        c = a[None] + t[..., None] * ab[None]
        return np.linalg.norm(P[:, None, :] - c, axis=-1)

    def fits(self, pts, stems, O, OS):
        if len(O):
            d = np.linalg.norm(pts[:, None, :2] - O[None, :, :2], axis=-1)
            if (d < pts[:, None, 2] + O[None, :, 2] + CLEAR).any():
                return False
            if (self.seg_dist(O[:, :2], stems) < O[:, 2:3] + STEM).any():
                return False
        if OS and (self.seg_dist(pts[:, :2], OS) < pts[:, 2:3] + STEM).any():
            return False
        return True

    def search(self, gl, rho, start, O, OS, limit):
        th = start
        while th < limit:
            pts, stems = self.world(gl, th, rho)
            if self.fits(pts, stems, O, OS):
                return th
            th += 8 / rho
        return None

    def run(self, r1, gap):
        """Place every group; None if the circle is too small."""
        r2 = r1 + gap
        self.rb = r1 - BUS
        placed, at = [], []   # (pts, stems, (th, rho)) per group in order
        cursor = 0.0
        O, OS = np.zeros((0, 3)), []
        for ri, grs in enumerate(self.local):
            if ri:
                cursor += self.g['gap_arm'] / self.rb
            for gl in grs:
                best = None
                for rho in (r1, r2):
                    th = self.search(gl, rho, cursor, O, OS, cursor + 1.6)
                    if th is not None and (best is None or th < best[0] - 2 / rho):
                        best = (th, rho)
                if best is None or best[0] > 2 * math.pi:
                    return None
                pts, stems = self.world(gl, *best)
                placed.append((pts, stems, best))
                O = np.concatenate([O, pts])
                OS = OS + stems
                cursor = best[0]
        # the circle closes: how far round could the first group still go before it meets the last ones
        first = placed[0]
        O2 = np.concatenate([p for i, (p, _, _) in enumerate(placed) if i])
        OS2 = sum((s for i, (_, s, _) in enumerate(placed) if i), [])
        gl0 = self.local[0][0]
        th = self.search(gl0, first[2][1], cursor, O2, OS2, cursor + 2 * math.pi)
        if th is None:
            return None
        slack = first[2][0] + 2 * math.pi - th
        if slack < 0:
            return None
        return placed, slack

    def finish(self, placed, slack, r1, gap):
        """Spread the slack over the gaps (more between roots), turn the first root to the top, fill pos / bus / trays."""
        weights, n = [], 0
        for ri, grs in enumerate(self.local):
            for gi, _ in enumerate(grs):
                weights.append(3 if gi == 0 and ri else 1)
        weights.append(3)   # the closing gap
        total = sum(weights)
        k, acc = 0, 0.0
        heads, self.members = [], []
        for ri, grs in enumerate(self.local):
            hs = []
            self.members.append([self.roots[ri]])
            for gl in grs:
                acc += weights[k] * slack / total if k else 0
                th, rho = placed[k][2]
                th += acc
                for sid, (x, y) in gl['P'].items():
                    self.pos[sid] = (th + x / rho, rho + y)
                for lab, (x, y) in gl['labels'].items():
                    self.label_at[lab] = (th + x / rho, rho + y)
                for sid, x0, x1, y0, y1 in gl['trays']:
                    self.trays.append((sid, th + x0 / rho, th + x1 / rho, rho + y0, rho + y1))
                hs += [self.pos[t][0] for t in gl['tops']]
                self.members[-1] += list(gl['P'])
                k += 1
            heads.append(hs)
        r0 = self.rb - HUB_GAP
        for root, hs in zip(self.roots, heads):
            self.pos[root] = ((min(hs) + max(hs)) / 2, r0)
            self.bus[root] = self.rb
        spin = -self.pos[self.roots[0]][0]
        self.pos = {s: (a + spin, r) for s, (a, r) in self.pos.items()}
        self.label_at = {s: (a + spin, r) for s, (a, r) in self.label_at.items()}
        self.trays = [(s, a0 + spin, a1 + spin, r0_, r1_) for s, a0, a1, r0_, r1_ in self.trays]
        self.heads = [[h + spin for h in hs] for hs in heads]
        self.r1, self.gap = r1, gap

    def solve(self):
        best = None
        for gap in (170, 230, 290):
            lo, hi = R1_MIN - 8, 1400
            while hi - lo > 8:
                mid = (lo + hi) / 2
                if self.run(mid, gap):
                    hi = mid
                else:
                    lo = mid
            res = self.run(hi, gap)
            if not res:
                continue
            placed, slack = res
            outer = max(math.hypot(p[0], p[1]) + p[2] for pts, _, _ in placed for p in pts)
            if best is None or outer < best[0] - 1:
                best = (outer, hi, gap, placed, slack)
        if best is None:
            raise SystemExit('layout: nothing fits')
        outer, r1, gap, placed, slack = best
        self.finish(placed, slack, r1, gap)
        return outer

    # ---- results
    def xy(self, sid):
        a, r = self.pos[sid]
        return r * math.sin(a), -r * math.cos(a)

    def outer(self):
        out = max(math.hypot(*self.xy(s['sid'])) + self.size(s['sid']) / 2 for s in self.f.slots)
        return max([out] + [r + 14 for _, r in self.label_at.values()])

    def wedges(self):   # per root: (start, end, middle) angles, the boundaries halfway between neighbours
        spans = []
        for root, mem in zip(self.roots, self.members):
            angs = [self.pos[m][0] for m in mem]
            spans.append((min(angs), max(angs), self.pos[root][0]))
        out = []
        n = len(spans)
        for i, (a0, a1, mid) in enumerate(spans):
            pa1 = spans[i - 1][1] - (2 * math.pi if i == 0 else 0)
            na0 = spans[(i + 1) % n][0] + (2 * math.pi if i == n - 1 else 0)
            out.append(((a0 + pa1) / 2, (a1 + na0) / 2, mid))
        return out

    def worst(self):
        ids = [s['sid'] for s in self.f.slots]
        P = {i: self.xy(i) for i in ids}
        bad = []
        for ii, i in enumerate(ids):
            for j in ids[ii + 1:]:
                d = math.hypot(P[j][0] - P[i][0], P[j][1] - P[i][1])
                need = (self.size(i) + self.size(j)) / 2 + 8
                if d < need:
                    bad.append((round(d), self.f.slot(i)['node'].name, self.f.slot(j)['node'].name))
        return bad


def lay_out(flat, roots, g, label_chars):
    L = Layout(flat, roots, g, label_chars)
    L.solve()
    return L, L.wedges()


def label_geo(L, flat):
    out = []
    for i, lab in enumerate(flat.labels):
        a, r = L.label_at[i]
        out.append(dict(x=r * math.sin(a), y=-r * math.cos(a), phi=a, arm=lab['arm'], head=lab['head'], name=lab['name']))
    return out


def png(path, L, flat, labels, wedges, title):
    from PIL import Image, ImageDraw, ImageFont
    R = L.outer() + 60
    S = 1600 / (2 * R)
    img = Image.new('RGB', (1600, 1600), (12, 12, 24))
    d = ImageDraw.Draw(img)
    font = ImageFont.truetype(str(BASE.parent / 'NotoSerifSC-Regular.ttf'), 12)
    big = ImageFont.truetype(str(BASE.parent / 'NotoSerifSC-Regular.ttf'), 16)
    T = lambda x, y: (800 + x * S, 800 + y * S)
    P = lambda a, r: T(r * math.sin(a), -r * math.cos(a))
    d.ellipse([T(-R + 30, -R + 30), T(R - 30, R - 30)], outline=(60, 55, 40), width=2)
    for a0, a1, _ in wedges:
        d.line([P(a0, L.rb - HUB_GAP), P(a0, R - 30)], fill=(40, 40, 60))
    def arc(r, a0, a1, col, w=1):
        n = max(2, int(abs(a1 - a0) * r * S / 4))
        d.line([P(a0 + (a1 - a0) * i / n, r) for i in range(n + 1)], fill=col, width=w)
    tray_of = {t[0] for t in L.trays}
    for s in flat.slots:
        if not s['pars']:
            d.line([T(0, 0), T(*L.xy(s['sid']))], fill=(50, 50, 70))
            continue
        p = s['pars'][0]
        if p in tray_of:
            continue
        for p in s['pars']:
            col = (150, 90, 90) if s['excl'] else (90, 90, 120)
            if p in L.bus:   # out of the root: down to the bus, round it, straight up
                ap, rp = L.pos[p]
                a, r = L.pos[s['sid']]
                arc(L.bus[p], ap, a, col)
                d.line([P(a, L.bus[p]), P(a, r)], fill=col)
            else:
                d.line([T(*L.xy(p)), T(*L.xy(s['sid']))], fill=col)
    for root in L.bus:
        d.line([P(L.pos[root][0], L.pos[root][1]), P(L.pos[root][0], L.bus[root])], fill=(90, 90, 120))
    for sid, a0, a1, r0, r1 in L.trays:
        ap, rp = L.pos[sid]
        d.line([P(ap, rp), P(ap, r0)], fill=(90, 90, 120))
        arc(r0, a0, a1, (90, 110, 140), 2); arc(r1, a0, a1, (60, 70, 90), 1)
        d.line([P(a0, r0), P(a0, r1)], fill=(60, 70, 90)); d.line([P(a1, r0), P(a1, r1)], fill=(60, 70, 90))
    for s in flat.slots:
        x, y = T(*L.xy(s['sid']))
        rr = L.size(s['sid']) * S / 2
        n = s['node']
        col = (230, 200, 120) if n.key else (120, 200, 230) if n.choice else (200, 120, 230) if s['excl'] else (180, 180, 190)
        d.ellipse([x - rr, y - rr, x + rr, y + rr], fill=(12, 12, 24), outline=col, width=2)
        d.text((x, y + rr + 1), n.name, fill=(150, 150, 160), font=font, anchor='mt')
    for lab in labels:
        d.text(T(lab['x'], lab['y']), lab['name'], fill=(240, 200, 140), font=big, anchor='mm')
    d.text((20, 20), title, fill=(255, 255, 255), font=big)
    img.save(path)
