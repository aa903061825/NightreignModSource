"""Lay out each hero's tree and emit out/yongye_tree.h.
Usage: py -3 scripts/tree/tree_gen.py [data.json | design.html] [--png DIR]

Each hero has up to four branches (绝招 / 技艺 / 能力 / 属性). The 绝招 branch always starts at the 绝招 node: lit from
the start, its pick is the 绝招 in use (the hero's own, the shared ones, the hero's own swaps). Trees differ per hero, so
all heroes' slots sit in one table, hero h owning kHeroFrom[h] .. kHeroFrom[h + 1]."""
import copy
import json
import math
import re
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import tree_v11_content as tc   # noqa: E402  (N / X / Lane / C / O, hero names and kits)
import icon_pick
import tree_v11_gen as g11      # noqa: E402  (icons, Emit, Flat, Layout)
# the package's own menu art cut to data/icons-extra (build_yy_icons.py packs it) counts as an icon
g11.HAVE |= {q.stem for q in (Path(__file__).resolve().parents[2] / 'data/icons-extra').glob('MENU_*.png')}
# r66 the other heroes' talent glyphs, C8xxxx (data/icons-r66/cut, slice_r66.py) count as generated glyphs too
R66_CUT = Path(__file__).resolve().parents[2] / 'data/icons-r66/cut'
_check_icon = g11.check_icon
g11.check_icon = lambda tok, where: tok if tok in icon_pick.cells else _check_icon(tok, where)
# the ERR pots' item art (红狮子火焰壶, 大壶…) is cut from the merged menu atlas to data/icons-extra too
EXTRA_ITEMS = Path(__file__).resolve().parents[2] / 'data/icons-extra'
_check_icon2 = g11.check_icon
g11.check_icon = lambda tok, where: tok if tok and re.fullmatch(r'I\d{5}', tok) and (EXTRA_ITEMS / f'MENU_ItemIcon_{tok[1:]}.png').exists() else _check_icon2(tok, where)
R0_MAX = 230     # r18: how far out the branch roots sit at most
g11.STEM = 24   # r18: a stem passing a node keeps clearly off it (at 9 px it read as hanging on that node)
g11.CLEAR = 30   # r18: room between neighbouring subtrees (names and rank pills of neighbours touched at 16)
g11.GEO['hero']['gap_arm'] = 110   # r18: and more between branches
g11.R1_MIN = 270   # hero trees are small: the inner ring closer in (roots still clear the hub)

HERE = Path(__file__).resolve().parent
W = HERE.parent.parent
OUT = W / 'out/yongye_tree.h'
BRANCHES = ['绝招', '技艺', '能力', '属性']
SHOW = ['绝招', '技艺', '能力', '出击']   # r16: was 通用   # the 4th branch holds the common layer (转职, weapons, 战技, spells)
FALLBACK = ['U', 'T', 'E', 'M40331']
STAT_ICON = {'生命力': 'M40103', '集中力': 'P32002', '耐力': 'S20022', '力气': 'P34100', '灵巧': 'M40417', '智力': 'M40066',
             '信仰': 'M40067', '感应': 'P30002'}
# classrename dedicated engraved glyphs C80200..C80214 (data/icons-r66/sheet0c.png) per 能力倾向 option name
CLASS_ICON = {'集中': 'C80200', '智力': 'C80201', '信仰': 'C80202', '感应': 'C80203',
              '力气': 'C80204', '敏捷': 'C80205', '智信': 'C80206', '集信': 'C80207',
              '集智': 'C80208', '力敏': 'C80209', '生力': 'C80210', '生耐': 'C80211',
              '耐敏': 'C80212', '感敏': 'C80213', '感力': 'C80214'}
SRC = {'relic': 'h', 'new': 'n', 'newmech': 'x'}
COMMON_ICON = {'双月': 'M40125', '凋零': 'M40131'}
SWAP_TINT = ['~t', '~b', '~v']


def load(path):
    text = Path(path).read_text(encoding='utf-8-sig')
    if path.suffix.lower() in ('.html', '.htm'):
        m = re.search(r'<script[^>]*id=["\']tree-data["\'][^>]*>(.*?)</script>', text, re.S)
        if not m:
            raise SystemExit(f'{path}: no <script id="tree-data"> block')
        text = m.group(1)
    data = json.loads(text)
    if data.get('version') != 1:
        raise SystemExit('tree data: version must be 1')
    return data


def stat_icon(desc):
    m = re.search(r'提升([^，,]+)', desc)
    for w in re.split('[、和]', m.group(1) if m else ''):
        if w in STAT_ICON:
            return STAT_ICON[w]
    return 'M40331'


# ------------------------------------------------------------------ data → tc nodes
def hero_trees(h, hd):
    """The hero's branch roots (None for an empty branch) and, per node object, its onlyUlt mask."""
    name = hd['name']
    ults = hd['ults']
    if not ults or ults[0].get('kind') != 'own':
        raise SystemExit(f'{name}: ults must start with the hero\'s own (kind "own")')
    ult_ix = {u['name']: k for k, u in enumerate(ults)}
    swaps = 0

    def ult_icon(u):
        nonlocal swaps
        if u.get('icon'):   # an ult with its own art (执行者's 水鸟回旋)
            return u['icon']
        if u['kind'] == 'own':
            return f'U{h}'
        if u['kind'] == 'swap':
            swaps += 1
            return f'U{h}{SWAP_TINT[(swaps - 1) % 3]}'
        return COMMON_ICON.get(u['name'], 'M40115')
    pick = tc.C('绝招', '换成另一个绝招，不消耗点数', [tc.O(u['name'], u['desc'], '原版' if u['kind'] == 'own' else 'x', 0, ult_icon(u))
                                               for u in ults], kind='ult', icon='U')
    nodes, mask, by_id = {'ult': pick}, {}, {}
    fmask, form_ix = {}, {}   # per node: the forms it works with (bit k = option k of the form node; 0 = any)
    pmask, pass_ix = {}, {}   # the same for the 能力 pick (执行者: 不屈／玛莲妮亚的意志)
    panel = any(nd['branch'] == '通用' for nd in hd['nodes'])   # r12: the common layer is a list beside the map
    for nd in hd['nodes']:
        if nd['branch'] == '通用':
            nd = dict(nd, branch='属性')
        nid = nd['id']
        if not re.fullmatch(r'\w+', nid, re.A) or nid in by_id or nid == 'ult':
            raise SystemExit(f'{name}: bad or duplicate node id {nid!r}')
        if nd['branch'] not in BRANCHES:
            raise SystemExit(f'{name}/{nd["name"]}: unknown branch {nd["branch"]}')
        typ, cost, ranks = nd['type'], int(nd.get('cost', 1)), int(nd.get('ranks', 1))
        src = SRC.get(nd.get('src', 'new'), nd.get('src', 'n'))
        statpick = nd['branch'] == '属性' and nd['name'] in ('属性倾向', '转职', '能力倾向')
        if typ in ('pick1', 'pickN', 'pickSet'):   # r62: pickSet = several options, each once
            opts = []
            for o in nd.get('options') or []:
                ic = o.get('icon') or ((CLASS_ICON.get(o['name']) or stat_icon(o['desc'])) if statpick else g11.guess_icon(tc.N(o['name'], o['desc']), nd.get('icon') or FALLBACK[BRANCHES.index(nd['branch'])]))
                opts.append(tc.O(o['name'], o['desc'], SRC.get(o.get('src', 'new'), o.get('src', 'n')), int(o.get('cost', 1)), ic))
            if not opts:
                raise SystemExit(f'{name}/{nd["name"]}: a pick needs options')
            n = tc.C(nd['name'], nd['desc'], opts, multi=typ == 'pickN', kind='set' if typ == 'pickSet' else None,
                     icon=nd.get('icon') or (stat_icon(opts[0].eff) if statpick else None))
            # r19: 出击 gear: what an option puts in hand / needs in hand (one of) / says while out of reach
            n.gear = [(o.get('gives') or [], o.get('needs') or [], o.get('why', '')) for o in nd.get('options') or []]
            n.default = bool(nd.get('default'))   # option 0 is in hand while nothing is picked (free)
            n.view = [o.get('view') for o in nd.get('options') or []]   # r25: the game-style item preview
            n.start = [o.get('start') for o in nd.get('options') or []]   # r34: the relic SpEffect the option applies
            n.gearid = [o.get('gearId') for o in nd.get('options') or []]   # r35: (kind, id) the DLL writes in game
            if n.default and int(nd['options'][0].get('cost', 1)):
                raise SystemExit(f'{name}/{nd["name"]}: a default pick needs a free option 0')
        elif typ == 'tier':
            n = tc.T(nd['name'], nd['desc'], src, '每级提升一档', max(ranks, 2), cost=cost, icon=nd.get('icon'))
        elif typ == 'key':
            n = tc.K(nd['name'], nd['desc'], src, cost=cost, icon=nd.get('icon'))
        elif typ == 'normal':
            n = tc.N(nd['name'], nd['desc'], src, cost=cost, icon=nd.get('icon'))
        elif typ == 'form':   # a branch's start node that picks the form for free, like the 绝招 node
            ability = nd['branch'] == '能力'   # the 能力 branch's pick (nodes of the other one show locked, as 绝招's)
            if nd.get('parents') or (pass_ix if ability else form_ix):
                raise SystemExit(f'{name}/{nd["name"]}: a form node starts a branch, one per hero')
            opts = [tc.O(o['name'], o['desc'], SRC.get(o.get('src', 'new'), o.get('src', 'n')), 0, o.get('icon') or nd.get('icon'))
                    for o in nd['options']]
            n = tc.C(nd['name'], nd['desc'], opts, kind='ult', icon=nd.get('icon'))
            if ability:
                n.passroot = True
                pass_ix.update({o['name']: k for k, o in enumerate(nd['options'])})
            else:
                n.formroot = True
                form_ix.update({o['name']: k for k, o in enumerate(nd['options'])})
            n.pickfx = [(k, int(o['fx'])) for k, o in enumerate(nd['options']) if o.get('fx')]   # the SpEffect option k puts on
        elif typ == 'info':   # a branch's start node: says what the branch is, always lit, no points
            # r23: with parents it is a free hub inside the 出击 branch (送葬者 携带道具: the carry categories fork from it)
            if nd.get('parents') and nd['branch'] != '属性':
                raise SystemExit(f'{name}/{nd["name"]}: an info hub only goes in the 出击 branch')
            n = tc.N(nd['name'], nd['desc'], src, cost=0, icon=nd.get('icon'))
            n.info = True
        else:
            raise SystemExit(f'{name}/{nd["name"]}: unknown type {typ}')
        n.branch = nd['branch']
        n.ae = nd.get('ae')   # a hero relic node
        n.dir = nd.get('dir')   # the direction shown under its name
        m = 0
        for u in nd.get('onlyUlt') or []:
            if u not in ult_ix:
                raise SystemExit(f'{name}/{nd["name"]}: onlyUlt {u} is not one of its 绝招')
            m |= 1 << ult_ix[u]
        mask[id(n)] = m
        fm = 0
        for u in nd.get('onlyForm') or []:
            if u not in form_ix:
                raise SystemExit(f'{name}/{nd["name"]}: onlyForm {u} is not a form (the form node comes first)')
            fm |= 1 << form_ix[u]
        fmask[id(n)] = fm
        pm = 0
        for u in nd.get('onlyPass') or []:
            if u not in pass_ix:
                raise SystemExit(f'{name}/{nd["name"]}: onlyPass {u} is not a 能力 option (the pick node comes first)')
            pm |= 1 << pass_ix[u]
        pmask[id(n)] = pm
        n.alt = []   # r53: (form mask, name, card, icon) as another 技艺 shows it
        for a in nd.get('alt') or []:
            bad = [f for f in a['forms'] if f not in form_ix]
            if bad:
                raise SystemExit(f'{name}/{nd["name"]}: alt form {bad} is not a form (the form node comes first)')
            # v27: an alt with 'need' shows once that node is taken, under every 技艺 (圣枪 → 猩红枪 with 血染穿刺)
            fm_ = sum(1 << form_ix[f] for f in a['forms']) if a['forms'] else 0xFFFFFFFF
            n.alt.append((fm_, a['name'], a['desc'], a.get('icon'), a.get('need')))
        by_id[nid] = (n, nd)
        nodes[nid] = n
    roots = {}
    kids = {k: [] for k in nodes}   # parent id → [(excl, child id)] in order
    for nid, (n, nd) in by_id.items():
        pars = nd.get('parents') or []
        if not pars:
            if n.branch == '绝招':
                raise SystemExit(f'{name}/{n.name}: a 绝招 node hangs on "ult" or another 绝招 node')
            if n.branch in roots:
                raise SystemExit(f'{name}: branch {n.branch} has two starting nodes ({roots[n.branch].name}, {n.name})')
            roots[n.branch] = n
        for p in pars:
            if p not in nodes:
                raise SystemExit(f'{name}/{n.name}: parent {p} not found')
            pb = '绝招' if p == 'ult' else by_id[p][0].branch
            if pb != n.branch:
                raise SystemExit(f'{name}/{n.name}: parent {p} is in another branch')
            kids[p].append((nd.get('excl'), nid))
    roots['绝招'] = pick   # always there, with or without nodes under it
    pick.pickfx = [(k, int(u['fx'])) for k, u in enumerate(ults) if u.get('fx')]
    for p, ks in kids.items():   # hang the children: an exclusive group becomes an X of titled lanes
        parent = nodes[p]
        groups = {}
        for ex, c in ks:
            if ex:
                if ex not in groups:
                    groups[ex] = tc.X()
                    parent.kids.append(groups[ex])
                groups[ex].append(tc.Lane(by_id[c][1].get('lane') or nodes[c].name, nodes[c]))   # lane: the form's title on the map
            else:
                parent.kids.append(nodes[c])
        for ex, x in groups.items():
            if len(x) < 2:
                raise SystemExit(f'{name}: exclusive group {ex} under {parent.name} has one member')
    return [roots.get(b) for b in BRANCHES], mask, len(ults), fmask, panel, pmask


# ------------------------------------------------------------------ layout (roots without children allowed)
class Layout(g11.Layout):
    def __init__(self, flat, roots, g, label_chars, fneed=None):
        """fneed: slot → form mask. Under a form node only one form's nodes show at a time, so each form's subtrees are
        laid out as one group and the forms' groups sit on the same spot (one sector as wide as the widest form)."""
        self.fneed = fneed or {}
        super().__init__(flat, roots, g, label_chars)
        for ri, r in enumerate(roots):
            if not any(self.fneed.get(t) for t in self.tree_kids(r)):
                continue
            grs = [gr for gr in self.groups[ri] if not any(self.fneed.get(t) for t in gr)]
            forms = {}
            for t in self.tree_kids(r):
                if self.fneed.get(t):
                    forms.setdefault(self.fneed[t], []).append(t)
            parts = [self.lay_group(ts) for ts in forms.values()]
            # groups), so a smaller form leaves its spare room at the far end, not a gap on both sides
            los = [min(x - self.size(s) / 2 for s, (x, y) in pp['P'].items()) for pp in parts]
            for pp, lo in zip(parts, los):
                dx = min(los) - lo
                pp['P'] = {s: (x + dx, y) for s, (x, y) in pp['P'].items()}
                pp['labels'] = {k: (x + dx, y) for k, (x, y) in pp['labels'].items()}
                pp['trays'] = [(s, x0 + dx, x1 + dx, y0, y1) for s, x0, x1, y0, y1 in pp['trays']]
            merged = dict(tops=[t for p in parts for t in p['tops']], P={}, trays=[], labels={})
            for p in parts:
                merged['P'].update(p['P'])
                merged['trays'] += p['trays']
                merged['labels'].update(p['labels'])
            self.groups[ri] = grs + [merged['tops']]
            self.local[ri] = [self.lay_group(gr) for gr in grs] + [merged]
            for gl in self.local[ri]:
                self.arrays(gl)

    @staticmethod
    def reach(pts, best):   # how far round (angle) a placed group's nodes and labels reach
        th = best[0]
        a = np.arctan2(pts[:, 0], -pts[:, 1])
        d = (a - th + math.pi) % (2 * math.pi) - math.pi
        return float((th + d + pts[:, 2] / np.maximum(np.hypot(pts[:, 0], pts[:, 1]), 1)).max())

    def form_of(self, sid):   # the form mask a slot inherits from its top under the form node
        p = self.f.slot(sid)
        while p['pars']:
            if self.fneed.get(p['sid']):
                return self.fneed[p['sid']]
            p = self.f.slot(p['pars'][0])
        return 0

    def worst(self):   # nodes of different forms never show together
        ids = [s['sid'] for s in self.f.slots]
        P = {i: self.xy(i) for i in ids}
        F = {i: self.form_of(i) for i in ids}
        bad = []
        for ii, i in enumerate(ids):
            for j in ids[ii + 1:]:
                if F[i] and F[j] and not F[i] & F[j]:
                    continue
                d = math.hypot(P[j][0] - P[i][0], P[j][1] - P[i][1])
                if d < (self.size(i) + self.size(j)) / 2 + 8:
                    bad.append((round(d), self.f.slot(i)['node'].name, self.f.slot(j)['node'].name))
        return bad

    def run(self, r1, gap):
        r2 = r1 + gap
        self.rb = r1 - g11.BUS
        placed, self.lone = [], {}
        cursor = 0.0
        O, OS = np.zeros((0, 3)), []
        for ri, grs in enumerate(self.local):
            if ri:
                # r18: a branch starts past everything of the branches before it: its stems never run past their nodes
                cursor = max([cursor] + [self.reach(pts, b) for pts, _, b in placed]) + self.g['gap_arm'] / self.rb
            if not grs:   # a root alone: it takes its own width on the bus
                w = (g11.NODE['root'] + 40) / (self.rb - g11.HUB_GAP)   # roots sit on the inner ring
                self.lone[ri] = cursor + w / 2
                cursor += w
                continue
            for gl in grs:
                best = None
                for rho in (r1,):   # r18: one ring: every subtree hangs straight off its branch's arc (a stem out to a
                    # second ring ran past the first ring's nodes and their names and read as hanging on them)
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
        if not placed:
            return None
        if len(placed) == 1:
            slack = 2 * math.pi - cursor - 1.0
            return (placed, slack) if slack >= 0 else None
        first = placed[0]
        O2 = np.concatenate([p for i, (p, _, _) in enumerate(placed) if i])
        OS2 = sum((s for i, (_, s, _) in enumerate(placed) if i), [])
        gl0 = next(grs[0] for grs in self.local if grs)
        th = self.search(gl0, first[2][1], cursor, O2, OS2, cursor + 2 * math.pi)
        if th is None:
            return None
        slack = first[2][0] + 2 * math.pi - th - self.g['gap_arm'] / self.rb   # r18: the last branch and the first keep the same gap
        return (placed, slack) if slack >= 0 else None

    def finish(self, placed, slack, r1, gap):
        weights = []
        for ri, grs in enumerate(self.local):
            for gi, _ in enumerate(grs):
                weights.append(3 if gi == 0 and ri else 1)
        weights.append(3)
        total = sum(weights)
        k, acc = 0, 0.0
        heads, self.members = [], []
        for ri, grs in enumerate(self.local):
            hs = []
            self.members.append([self.roots[ri]])
            if not grs:
                hs.append(self.lone[ri] + acc)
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
        r0 = min(self.rb - g11.HUB_GAP, R0_MAX)   # r18: the branch roots stay near the middle, a stem runs out to their arc
        for ri, (root, hs) in enumerate(zip(self.roots, heads)):
            self.pos[root] = ((min(hs) + max(hs)) / 2, r0)
            if self.local[ri]:
                self.bus[root] = self.rb
        spin = -self.pos[self.roots[0]][0]
        self.pos = {s: (a + spin, r) for s, (a, r) in self.pos.items()}
        self.label_at = {s: (a + spin, r) for s, (a, r) in self.label_at.items()}
        self.trays = [(s, a0 + spin, a1 + spin, r0_, r1_) for s, a0, a1, r0_, r1_ in self.trays]
        self.heads = [[h + spin for h in hs] for hs in heads]
        self.r1, self.gap = r1, gap


def fmt(v):
    return f'{v:.1f}f'


def main():
    global OWN
    OWN = json.loads((W / 'data/start-rows.json').read_text(encoding='utf-8'))['ownWeapon']
    args = [a for a in sys.argv[1:]]
    out_png = None
    if '--png' in args:
        i = args.index('--png')
        out_png = Path(args[i + 1])
        del args[i:i + 2]
    src = Path(args[0]) if args else W / 'data/hero_trees.json'
    data = load(src)
    by_name = {h['name']: h for h in data['heroes']}
    missing = [x.name for x in tc.HEROES if x.name not in by_name]
    if missing:
        raise SystemExit(f'tree data: no tree for {", ".join(missing)}')
    em = g11.Emit()
    slots, defs, where, labels, label_names, sets = [], [], [], [], [], []
    alt_rows = []   # r53
    hero_from, ult_root, branch_root, skill_set, outer, branch_geo, trays, ult_need, slot_hero = [], [], [], [], [], [], [], [], []
    ult_counts, slot_pars, slot_excl = [], [], []
    form_root, form_need = [], []
    pass_root, pass_need, pick_fx = [], [], []
    panel_of, dir_count, dir_rows, dir_mask = [], [], [], []
    gear_rows, gear_tags, slot_default = [], [], []   # r19
    view_rows = []   # r25
    start_rows = []   # r34
    carry_rows = []   # v23: carry_slots.py -> data/carry-slots.json
    CARRY = json.loads((W / 'data/carry-slots.json').read_text(encoding='utf-8'))
    stat_rows = []   # v24: class_stats.py -> data/class-stats.json
    CLASS = json.loads((W / 'data/class-stats.json').read_text(encoding='utf-8'))
    gear_id_rows = []   # r35
    fx_rows = []
    for h, hero in enumerate(tc.HEROES):
        hd = by_name[hero.name]
        broots, mask, nults, fmask, panel, pmask = hero_trees(h, hd)
        ult_counts.append(nults)
        panel_of.append(1 if panel else 0)
        base = len(slots)
        f = g11.Flat(base, len(sets))
        # r12: the 通用 layer (a list beside the map, not on it) is walked after the map is laid out
        present = [(b, r) for b, r in enumerate(broots) if r is not None and not (panel and b == 3)]
        roots = [f.walk(r, -1, b, 255) for b, r in present]
        chars = {i: len(lab['name']) for i, lab in enumerate(f.labels)}
        # child that forks (a generic trunk: 恍惚延绵, 骨触愈合, 感知共鸣) lays out with the trunk as its root, so the
        # fork keeps the bus (stem, ring, straight out); afterwards the trunk moves in onto the stem and the root further in.
        kids = {s['sid']: [] for s in f.slots}
        for s in f.slots:
            if len(s['pars']) == 1:
                kids[s['pars'][0]].append(s['sid'])
        trunk = {r: kids[r][0] for r in roots if len(kids[r]) == 1 and len(kids[kids[r][0]]) >= 2}
        L = Layout(f, [trunk.get(r, r) for r in roots], g11.GEO['hero'], chars, {s['sid']: fmask.get(id(s['node']), 0) for s in f.slots})
        L.solve()
        if trunk:
            r_trunk = L.rb - g11.HUB_GAP            # the trunk: a node's gap inside the bus ring
            r_root = max(150.0, r_trunk - 95)       # every root of this hero further in (the middle is small since r29)
            for r in roots:
                t = trunk.get(r)
                a = L.pos[t if t is not None else r][0]
                if t is not None:
                    L.pos[t] = (a, r_trunk)
                L.pos[r] = (a, r_root)
        bad = L.worst()
        if bad:
            print(f'{hero.name}: {len(bad)} pairs too close, e.g.', bad[:4])
        wedges = L.wedges()
        if out_png:
            out_png.mkdir(parents=True, exist_ok=True)
            lg = g11.label_geo(L, f)
            g11.png(out_png / f'layout-{h}.png', L, f, lg, wedges, f'{hero.name} {len(f.slots)} slots, outer {L.outer():.0f}')
        lab_base = len(labels)
        for i, lab in enumerate(g11.label_geo(L, f)):
            labels.append(dict(lab, head=lab['head']))
            label_names.append(lab['name'])
        outer.append(L.outer())
        panel_sids = set()
        if panel:
            n0 = len(f.slots)
            f.walk(broots[3], -1, 3, 255)
            panel_sids = {s['sid'] for s in f.slots[n0:]}
        # r12: the hero's directions (方向): name + a card, and per slot the directions it belongs to (bit k)
        dirs = hd.get('dirs') or []
        if len(dirs) > 6:
            raise SystemExit(f'{hero.name}: more than six directions')
        dix = {d['name']: k for k, d in enumerate(dirs)}
        loose = dix.get('不分方向')
        dir_count.append(len(dirs))
        dir_rows.append([(d['name'], d['desc']) for d in dirs] + [('', '')] * (6 - len(dirs)))
        hero_from.append(base)
        ult_root.append(roots[0])
        form_root.append(next((s['sid'] for s in f.slots if getattr(s['node'], 'formroot', False)), -1))
        pass_root.append(next((s['sid'] for s in f.slots if getattr(s['node'], 'passroot', False)), -1))
        def pass_of(sid):   # the 能力 option a slot works with: its own onlyPass, else the nearest parent's
            p = f.slot(sid)
            while True:
                m = pmask.get(id(p['node']), 0)
                if m or not p['pars']:
                    return m
                p = f.slot(p['pars'][0])
        br = [-1] * len(BRANCHES)
        for (b, _), r in zip(present, roots):
            br[b] = r
        if panel:
            br[3] = min(panel_sids)
        branch_root.append(br)
        sk = 0
        if br[1] >= 0:
            sk = next((s['excl'] for s in f.slots if s['excl'] and s['pars'] == [br[1]]), 0)
        skill_set.append(sk)
        geo = [(SHOW[b], '', -100.0, -100.0, -100.0) for b in range(len(BRANCHES))]
        for (b, _), w in zip(present, wedges):
            geo[b] = (SHOW[b], '', *w)
        branch_geo.append(geo)
        trays += L.trays
        for s in f.slots:
            n = s['node']
            slot_pars.append(s['pars'])
            slot_excl.append(s['excl'])
            x, y = (0.0, 0.0) if s['sid'] in panel_sids else L.xy(s['sid'])
            pars = (s['pars'] + [-1, -1, -1])[:3]
            lab = s['label'] + lab_base if s['label'] != 255 else 255
            slots.append(f'    {{{fmt(x)}, {fmt(y)}, {fmt(L.bus.get(s["sid"], 0))}, {{{pars[0]}, {pars[1]}, {pars[2]}}}, {s["excl"]}, {lab}, {s["arm"]}}}')
            defs.append(em.defn(n, FALLBACK[s['arm']], f'{hero.name}/{BRANCHES[s["arm"]]}'))
            for fm_, an, ad, ai, need in getattr(n, 'alt', None) or []:   # r53
                m = copy.copy(n)
                m.name, m.eff = an, ad
                if ai:
                    m.icon = ai
                ns = -1   # v27: the slot that has to be taken
                if need:
                    ns = next((t['sid'] for t in f.slots if t['node'].name == need), None)
                    if ns is None:
                        raise SystemExit(f'{hero.name}/{n.name}: alt needs {need}, not in the tree')
                alt_rows.append(f'    {{{s["sid"]}, {fm_}u, {ns}, {em.defn(m, FALLBACK[s["arm"]], f"{hero.name}/{an}")}}}')
            ult_need.append(mask.get(id(n), 0))
            if getattr(n, 'ae', None):
                fx_rows.append((s['sid'], int(n.ae)))
            slot_default.append(1 if getattr(n, 'default', False) else 0)
            for k, (gv, nd_, why) in enumerate(getattr(n, 'gear', None) or []):
                if not (gv or nd_):
                    continue
                bits = []
                for tags in (gv, nd_):
                    m = 0
                    for tg in tags:
                        if tg not in gear_tags:
                            gear_tags.append(tg)
                        m |= 1 << gear_tags.index(tg)
                    bits.append(m)
                if nd_ and not why:
                    raise SystemExit(f'{hero.name}/{n.name}: option {k} needs gear but says nothing (why)')
                gear_rows.append((s['sid'], k, bits[0], bits[1], why))
            for k, v in enumerate(getattr(n, 'view', None) or []):
                if v:
                    view_rows.append((s['sid'], k, v))
            for k, v in enumerate(getattr(n, 'start', None) or []):
                if v:
                    start_rows.append((s['sid'], k, int(v)))
                    if str(int(v)) in CARRY:
                        c = CARRY[str(int(v))]
                        carry_rows.append((s['sid'], k, *c['used'], c['pouch']))
                    if str(int(v)) in CLASS:
                        c = CLASS[str(int(v))]
                        stat_rows.append((s['sid'], k, c['up'], c['down']))
            for k, v in enumerate(getattr(n, 'gearid', None) or []):
                if v:
                    gear_id_rows.append((s['sid'], k, int(v[0]), int(v[1])))
            form_need.append(L.form_of(s['sid']))
            pass_need.append(pass_of(s['sid']))
            for k, fx in getattr(n, 'pickfx', None) or []:
                pick_fx.append((s['sid'], k, fx))
            slot_hero.append(h)
            dm = 0
            nd_dir = getattr(n, 'dir', None)
            for dn in (nd_dir or '').split('、'):
                if dn in dix:
                    dm |= 1 << dix[dn]
            if not nd_dir and loose is not None and s['sid'] not in panel_sids and s['pars'] and s['arm'] != 3 and not getattr(n, 'formroot', False):
                dm |= 1 << loose
            if nd_dir and nd_dir != '本体' and not dm:
                raise SystemExit(f'{hero.name}/{n.name}: direction {nd_dir} is not in dirs')
            dir_mask.append(dm)
            text = f'{hero.name} · {SHOW[s["arm"]]}'
            if getattr(n, 'dir', None):
                text = f'{SHOW[s["arm"]]} · {n.dir}'
            elif lab != 255:
                text += f' · {label_names[lab]}'
            where.append(text)
        sets += f.sets
        if max(len(s['pars']) for s in f.slots) > 3:
            raise SystemExit(f'{hero.name}: a node with more than three parents')
    total = len(slots)
    hero_from.append(total)

    # the exclusive heads above every slot (itself included)
    def heads(i):
        out, p = [], i
        while True:
            if slot_excl[p]:
                out.append(p)
            if not slot_pars[p]:
                break
            p = slot_pars[p][0]
        return out
    head_rows = [heads(i) for i in range(total)]
    for i in range(total):
        if len(slot_pars[i]) > 1 and len({tuple(heads(p)) for p in slot_pars[i]}) > 1:
            raise SystemExit(f'merge across exclusive sets at slot {i}')
    if max(len(r) for r in head_rows) > 3:
        raise SystemExit('exclusive sets nest deeper than 3')
    set_start, set_list = [0], []
    for m in sets:
        set_list += m
        set_start.append(len(set_list))

    q = g11.q
    if len(gear_tags) > 32:
        raise SystemExit('more than 32 gear tags')
    view_text = ',\n'.join(f'    {{{sid}, {k}, {v["role"]}, {v.get("rarity", 0)}, {v.get("atk", 0)}, {q(v.get("stat", "攻击"))}, {q(v.get("name", ""))}, '
                          f'{q(v.get("icon", ""))}, {q(v.get("status", ""))}, {q(v.get("art", ""))}, {q(v.get("artIcon", ""))}}}'
                          for sid, k, v in view_rows) or '    {-1, 0, 0, 0, 0, "", "", "", "", "", ""}'
    start_text = ',\n'.join(f'    {{{sid}, {k}, {v}}}' for sid, k, v in start_rows) or '    {-1, 0, 0}'
    carry_text = ',\n'.join(f'    {{{sid}, {k}, {{{a}, {b}, {c}}}, {p}}}' for sid, k, a, b, c, p in carry_rows) or '    {-1, 0, {0, 0, 0}, 0}'
    stat_text = ',\n'.join(f'    {{{sid}, {k}, {u}, {d}}}' for sid, k, u, d in stat_rows) or '    {-1, 0, 0, 0}'
    gear_id_text = ',\n'.join(f'    {{{sid}, {k}, {t}, {v}}}' for sid, k, t, v in gear_id_rows) or '    {-1, 0, 0, 0}'
    gear_text = ',\n'.join(f'    {{{s}, {k}, {gv}u, {nd_}u, {q(why)}}}' for s, k, gv, nd_, why in gear_rows) or '    {-1, 0, 0u, 0u, ""}'
    slot_rows = ',\n'.join(slots)
    head_text = ',\n'.join('    {' + ', '.join(str(x) for x in (r + [-1, -1, -1])[:3]) + '}' for r in head_rows)
    def_rows = ',\n'.join('    ' + t for t in defs)
    alt_text = ',\n'.join(alt_rows) or '    {-1, 0u, -1, {"", "", "", "", 0, 1, 0, "", 0}}'   # r53
    hero_info = ',\n'.join(f'    {{{q(x.name)}, {q(x.weapon)}, {q(x.weapon_icon)}, {q(x.skill[0])}, {q(x.skill[1])}, {q(x.passive[0])}, '
                           f'{q(x.passive[1])}, {q(x.ult0[0])}, {q(x.ult0[1])}}}' for x in tc.HEROES)
    geo_rows = ',\n'.join('    {' + ', '.join(f'{{{q(n)}, {q(s)}, {a:.4f}f, {b:.4f}f, {c:.4f}f}}' for n, s, a, b, c in geo) + '}' for geo in branch_geo)
    tray_rows = ',\n'.join(f'    {{{s}, {a0:.4f}f, {a1:.4f}f, {fmt(r0)}, {fmt(r1)}}}' for s, a0, a1, r0, r1 in trays) or '    {-1, 0, 0, 0, 0}'
    dir_text = ',\n'.join('    {' + ', '.join(f'{{{q(a)}, {q(b)}}}' for a, b in rows) + '}' for rows in dir_rows)
    label_rows = ',\n'.join(f'    {{{fmt(l["x"])}, {fmt(l["y"])}, {l["phi"]:.4f}f, {l["arm"]}, {l["head"]}}}' for l in labels) or '    {0, 0, 0, 0, -1}'
    text = f"""// Generated by scripts/tree_v12_gen.py from {src.name} - do not edit.
// 夜咒 talent data: every hero's own tree (绝招 / 技艺 / 能力 / 属性), each laid out on its own round map (map units, the
// hub at 0,0). All heroes' slots share one table: hero h owns kHeroFrom[h] .. kHeroFrom[h + 1]. Rules: yongye_model.h.
#pragma once
#include <cstdint>

namespace yongye {{

// effect: the player's text (the game's own voice, no numbers); values: design numbers (none yet).
// src (design notes): h = a hero relic effect moved into the tree, n = new SpEffect, x = new action / behaviour work.
// icon: M / P / S = MenuIcon / PropertyIcon / StatusIcon; "T" "U" "E" "W" = the hero's 技艺 / 绝招 / emblem / weapon
// art ("U3" = hero 3's), "~v" etc. = a recoloured copy.
struct Option {{ const char* name; const char* effect; const char* values; const char* src; uint8_t cost; const char* icon; }};
// Multi: any number, each costs its points. Single / Borrow: one at a time (switching refunds).
// Set (r62): several options at once, each once; one bit per option like Single.
// Ult: the 绝招 node, one pick at a time, free; option 0 (the hero's own) counts as picked while nothing else is.
enum class Pick : uint8_t {{ None, Multi, Single, Borrow, Ult, Set }};
struct Choice {{ Pick kind; uint8_t count; const Option* opts; }};
// Tier: each level swaps to the next tier of one effect (they never stack). Key: a capstone.
// Info: a branch's start node that only tells what the branch is about (always lit, no points), like the 绝招 node.
enum : uint8_t {{ kFlagTier = 1, kFlagAttr = 2, kFlagKey = 4, kFlagInfo = 8 }};
struct Def {{ const char* name; const char* effect; const char* values; const char* src; uint8_t cost, ranks, flags; const char* icon; int16_t choice; }};
// bus: edges to its children run down to this ring, round it, then straight out (0 = straight edges).
// par: the nodes it opens from, any one of them holding a point opens it (-1 = none; no parent = a branch root);
// excl: the exclusive set it heads (0 = none); label: the direction it sits in (255 = none); arm: its branch.
struct Slot {{ float x, y, bus; int16_t par[3]; uint8_t excl, label, arm; }};
struct Tray {{ int16_t parent; float p0, p1, r0, r1; }};
struct LabelGeo {{ float x, y, phi; uint8_t arm; int16_t head; }};
struct ArmGeo {{ const char* name; const char* sub; float p0, p1, mid; }};   // mid = -100: the hero has no such branch
struct Hero {{ const char* name; const char* weapon; const char* weaponIcon; const char* skill; const char* skillFx; const char* passive;
              const char* passiveFx; const char* ult; const char* ultFx; }};

inline constexpr int kHeroCount = {len(tc.HEROES)}, kBranchCount = {len(BRANCHES)}, kSlotTotal = {total};
inline constexpr int kLabels = {max(1, len(labels))}, kSets = {len(sets)}, kTrays = {max(1, len(trays))};
inline constexpr int16_t kHeroFrom[kHeroCount + 1] = {{{', '.join(map(str, hero_from))}}};
inline constexpr int16_t kUltRoot[kHeroCount] = {{{', '.join(map(str, ult_root))}}};   // the 绝招 node
inline constexpr int16_t kFormRoot[kHeroCount] = {{{', '.join(map(str, form_root))}}};   // the 技艺 form node (-1 = none)
inline constexpr int16_t kPassRoot[kHeroCount] = {{{', '.join(map(str, pass_root))}}};   // the 能力 pick node (-1 = none)
inline constexpr uint8_t kUltCount[kHeroCount] = {{{', '.join(map(str, ult_counts))}}};
inline constexpr int16_t kBranchRoot[kHeroCount][kBranchCount] = {{{', '.join('{' + ', '.join(map(str, r)) + '}' for r in branch_root)}}};
inline constexpr uint8_t kSkillSet[kHeroCount] = {{{', '.join(map(str, skill_set))}}};   // the 技艺 forms (0 = none)
inline constexpr float kHeroOuter[kHeroCount] = {{{', '.join(f'{o:.0f}.f' for o in outer)}}};
inline constexpr const char* kBranchNames[kBranchCount] = {{{', '.join(q(b) for b in SHOW)}}};

{em.options_text()}

inline constexpr Hero kHeroes[kHeroCount] = {{
{hero_info}}};

inline constexpr Slot kSlots[kSlotTotal] = {{
{slot_rows}}};
inline constexpr uint8_t kSlotHero[kSlotTotal] = {{{', '.join(map(str, slot_hero))}}};
// the 绝招 a node works with: bit k = option k of its hero's 绝招 node (0 = any)
inline constexpr uint32_t kUltNeed[kSlotTotal] = {{{', '.join(map(str, ult_need))}}};
// the 技艺 form a node works with (inherited from its top): bit k = option k of the form node (0 = any)
inline constexpr uint32_t kFormNeed[kSlotTotal] = {{{', '.join(map(str, form_need))}}};
// the 能力 option a node works with (own or the nearest parent's): bit k = option k of the 能力 pick (0 = any)
inline constexpr uint32_t kPassNeed[kSlotTotal] = {{{', '.join(map(str, pass_need))}}};
// option k of a pick node (绝招, 技艺 form, 能力) puts SpEffect sp on the player while in use (Core, OpTree raw entry)
struct PickFx {{ int16_t slot; uint8_t opt; int32_t sp; }};
inline constexpr int kPickFxCount = {len(pick_fx)};
inline constexpr PickFx kPickFx[{max(1, len(pick_fx))}] = {{{', '.join(f'{{{a}, {b}, {c}}}' for a, b, c in pick_fx) or '{-1, 0, 0}'}}};
inline constexpr int16_t kHeads[kSlotTotal][3] = {{
{head_text}}};
inline constexpr int16_t kSetStart[kSets + 1] = {{{', '.join(map(str, set_start))}}};
inline constexpr int16_t kSetList[] = {{{', '.join(map(str, set_list)) or '-1'}}};
inline constexpr ArmGeo kBranchGeo[kHeroCount][kBranchCount] = {{
{geo_rows}}};
inline constexpr Tray kTray[kTrays] = {{
{tray_rows}}};
inline constexpr LabelGeo kLabelGeo[kLabels] = {{
{label_rows}}};
inline constexpr const char* kLabelNames[kLabels] = {{{', '.join(q(n) for n in label_names) or 'nullptr'}}};
inline constexpr Def kDefs[kSlotTotal] = {{
{def_rows}}};
inline constexpr const char* kWhere[kSlotTotal] = {{{', '.join(q(w) for w in where)}}};
// r53: a node as another 技艺 shows it: same slot, points and effect flag; its own name, card and glyph (DefIn)
// v27: need >= 0 = only while that slot is taken (圣枪 → 猩红枪 with 血染穿刺)
struct FormAlt {{ int16_t slot; uint32_t forms; int16_t need; Def def; }};
inline constexpr int kFormAltCount = {len(alt_rows)};
inline constexpr FormAlt kFormAlt[] = {{
{alt_text}}};
// r12: the 通用 layer of a hero sits in a list beside the map (its branch has no place on the map)
inline constexpr uint8_t kCommonPanel[kHeroCount] = {{{', '.join(map(str, panel_of))}}};
// r12: a hero's directions (方向): name and card text (main line, then "· " details); kDirMask: bit k = in direction k
struct DirInfo {{ const char* name; const char* idea; }};
inline constexpr int kDirMax = 6;
inline constexpr uint8_t kDirCount[kHeroCount] = {{{', '.join(map(str, dir_count))}}};
inline constexpr DirInfo kDirs[kHeroCount][kDirMax] = {{
{dir_text}}};
inline constexpr uint8_t kDirMask[kSlotTotal] = {{{', '.join(map(str, dir_mask))}}};
// r19: 出击 gear. An option of a pick may give gear (the weapon in hand, a 手杖 / 圣印记: bit k = kGearName[k]) and may
// need one of a set of it (the 战技 a weapon can take, 魔法 needs a 手杖); why = what the picker says while out of reach.
struct GearRule {{ int16_t slot; uint8_t opt; uint32_t gives, needs; const char* why; }};
inline constexpr int kGearRules = {len(gear_rows)};
inline constexpr GearRule kGear[{max(1, len(gear_rows))}] = {{
{gear_text}}};
inline constexpr const char* kGearName[{max(1, len(gear_tags))}] = {{{', '.join(q(x) for x in gear_tags) or 'nullptr'}}};
// r34: the relic SpEffect a 出击 pick applies in game (stateInfo 2102 start goods / 2105 start skill / 2128 start spell;
// the 「出击时…」 relic lines, vanilla and the user's own RelicExpansion ones).
struct StartFx {{ int16_t slot; uint8_t opt; int32_t sp; }};
inline constexpr int kStartFxCount = {len(start_rows)};
inline constexpr StartFx kStartFx[{max(1, len(start_rows))}] = {{
{start_text}}};
// v23 (feedback fd0b7182): the item-bar slots a carried option takes at counts 1..3 (stacks of its goods' maxNum; the pouch
// takes none and opens one per count). scripts/tree/carry_slots.py.
struct CarryUse {{ int16_t slot; uint8_t opt; uint8_t used[3]; uint8_t pouch; }};
inline constexpr int kCarryCount = {len(carry_rows)};
inline constexpr CarryUse kCarry[kCarryCount] = {{
{carry_text}}};
// v24 : the stats a 转职 option raises / lowers (bits 生命力
// 集中力 耐力 力气 灵巧 智力 信仰 感应, its HeroStatusParam Lv12 row; scripts/tree/class_stats.py). Two clash when one raises
// a stat the other raises or lowers; a node with these rows takes at most kStatPickMax of them.
struct OptStat {{ int16_t slot; uint8_t opt, up, down; }};
inline constexpr int kOptStatCount = {len(stat_rows)}, kStatPickMax = 2;
inline constexpr OptStat kOptStat[{max(1, len(stat_rows))}] = {{
{stat_text}}};
// r35: what a 出击 gear pick writes in game (Abyss nc_tree::GearOf): kind 1 = right hand 1 weapon (CharaInitParam), 2 = left
// hand 2 weapon (额外初始武器), 3 = the 战技 on the replaced weapon (SwordArtsParam id), 4 = the sorcery on the 手杖 (Magic id).
struct StartGear {{ int16_t slot; uint8_t opt, kind; int32_t id; }};
inline constexpr int kStartGearCount = {len(gear_id_rows)};
inline constexpr StartGear kStartGear[{max(1, len(gear_id_rows))}] = {{
{gear_id_text}}};
// r25: the game's own item preview of a 出击 pick's options . role 1 = the weapon in hand (its
// 战技 row shows a picked 战技 it can take), 2 = an extra weapon (its row shows a picked spell it casts), 3 = a 战技 (shown on
// the weapon in hand), 4 = a spell (shown on the 手杖 / 圣印记). icon / artIcon "I<id>" = the game's item icon; atk = the number under
// stat (base attack 攻击; r26: 魔法加成 / 祷告加成 for a 手杖 / 圣印记, 防御强度 for a shield).
struct GearView {{ int16_t slot; uint8_t opt, role, rarity; int16_t atk; const char* stat; const char* name; const char* icon; const char* status; const char* art; const char* artIcon; }};
inline constexpr int kGearViews = {len(view_rows)};
inline constexpr GearView kGearView[{max(1, len(view_rows))}] = {{
{view_text}}};
// a pick whose option 0 is in hand while nothing is picked (送葬者's own weapon): it counts as lit for its children
inline constexpr uint8_t kSlotDefault[kSlotTotal] = {{{', '.join(map(str, slot_default))}}};
inline constexpr const char* kHeroIdea[kHeroCount] = {{{', '.join(q(by_name[x.name].get('idea', '')) for x in tc.HEROES)}}};

// (merged line): a node that hangs a hero relic's effect (AttachEffect id; Abyss sends the picked ones to Core, OpTree)
struct NodeFx {{ int16_t slot; int32_t ae; }};
inline constexpr int kNodeFxCount = {len(fx_rows)};
inline constexpr NodeFx kNodeFx[{max(1, len(fx_rows))}] = {{{', '.join(f'{{{a}, {b}}}' for a, b in fx_rows) or '{-1, 0}'}}};
// each hero's own starting weapon (CharaInitParam right hand 1): the 战技 on it goes through the relic copy (2105)
inline constexpr int32_t kOwnWeapon[kHeroCount] = {{{', '.join(str(OWN[str(h)]) for h in range(len(tc.HEROES)))}}};

}}  // namespace yongye
"""
    # Apply the card edits made after layout. Custom inputs keep their own copy.
    if src.resolve() == (W / 'data/hero_trees.json').resolve():
        for old, new in json.loads((W / 'data/card_edits.json').read_text(encoding='utf-8')):
            text = text.replace(old, new, 1)
    OUT.parent.mkdir(exist_ok=True, parents=True)
    OUT.write_text(text, encoding='utf-8', newline='\n')
    print('heroes', len(tc.HEROES), 'slots', total, 'labels', len(labels), 'sets', len(sets), 'choices', len(em.choices) - 1,
          'outer', [round(o) for o in outer])
    print(OUT, text.count('\n'), 'lines')
    import card_fit
    bad = card_fit.misfits(card_fit.header_texts(OUT))
    if bad:
        print('\n'.join(bad))
        raise SystemExit(f'card_fit: {len(bad)} rows wrap')


if __name__ == '__main__':
    main()

