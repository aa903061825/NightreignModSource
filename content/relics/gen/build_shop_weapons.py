# The game builds a shop weapon from its EquipParamCustomWeapon carrier each time the list opens (a table with more than one
# entry is drawn again on every open, ), so the shop's carriers are all fixed recipes. Here:
#   - one single-result table per outcome (SwordArtsTableParam / AttachEffectTableParam / MagicTableParam), new rows;
#   - a band of slot carriers, one per weapon row a shelf can show (set rows + 多出售), new rows;
#   - for every shop carrier a recipe: which of its slots draw from which native pool (as single-result table ids, weighted);
#   - for every shop weapon: the 质变 it can take (EquipParamWeapon rows base + n*100 named "[Universal Affinity", with a
#     WeaponName, not excluded by the 独立质变 DLL) and the skill pool for each (carrier base + n*100 = that 质变's pool,
#     else the base carrier's).
# Core (RelicShop.inc) draws them when it makes a shelf and writes the slot carriers; the rows then sell the
# slot carrier. Pools: the weapon's own carrier (id == targetWeaponId, what drops use) slot by slot; a slot whose base has no
# pool keeps the shop's result unless another carrier of the same weapon has a pool holding it (same slot first).
# usage: py gen/build_shop_weapons.py   -> out/shop-weapons.json, out/RelicShopWeapons.generated.h
import collections, hashlib, json, struct, subprocess, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
IMPL = HERE.parent
DATA = IMPL / 'data' / 'shop-weapons'
OUT = IMPL / 'out'
BASE = IMPL / 'base/regulation.bin'
BASE_SHA = None   # filled from the first export; a moved base makes new exports
DEFS = Path(__file__).resolve().parents[3] / "tools/Nightreign-Regulation-CLI/dist/win-x64/schemas/NR/Defs"
INSPECT = Path(__file__).resolve().parents[3] / "tools/InspectParamRows/bin/Release/net8.0/InspectParamRows.exe"
MSG = IMPL / 'base/msg/zhocn'

SLOT_BASE, SA_BASE, AE_BASE, MG_BASE = 930600000, 930700000, 930710000, 930720000
SLOT_MAX, SA_MAX, AE_MAX, MG_MAX = 200, 400, 1000, 500
AFFINITY_CHANCE = 50          # % of shop weapons that get a 质变 (when the weapon has any)
EXTRA_WEAPONS = 6             # RelicShop.inc kMaxEach: 多出售 weapon rows a family can add
FAMS = [(20000, 24999, 'normal'), (25000, 29999, 'deep'), (30000, 34999, 'rare'), (35000, 39999, 'deeprare'),
        (40000, 44999, 'hollow'), (45000, 49999, 'deephollow'), (4000, 4999, 'legend'), (2000, 2999, 'final')]   # kFam order
TEMPLATE = {'cw': 930500140, 'sa': 100, 'ae': 808200200, 'mg': 930400000}

def sha(p): return hashlib.sha256(Path(p).read_bytes()).hexdigest()
OLD_FIELDS = {'EquipParamWeapon': 'originEquipWep,swordArtsTableId,rarity', 'ShopLineupParam': 'equipId,equipType,eventFlag_forRelease'}
def export(param, fields=None):
    DATA.mkdir(parents=True, exist_ok=True)
    # one file per field list (the exports keep their names)
    out = DATA / (f'{param}.json' if not fields or OLD_FIELDS.get(param) == fields else
                  f'{param}.{hashlib.sha256(fields.encode()).hexdigest()[:6]}.json')
    if out.is_file() and json.load(open(out, encoding='utf-8'))['regulationSha256'].lower() == sha(BASE):
        return out
    args = [str(INSPECT), 'nr', str(BASE), str(DEFS), param, '*', str(out)] + ([fields] if fields else [])
    r = subprocess.run(args, capture_output=True, encoding='utf-8', stdin=subprocess.DEVNULL)
    assert r.returncode == 0 and 'PASS' in r.stdout, (param, r.stdout[-400:], r.stderr[-400:])
    return out
def rows(param, fields=None):
    for r in json.load(open(export(param, fields), encoding='utf-8'))['rows']:
        c = {x['internalName']: x['value'] for x in r['cells']}; c['_id'] = r['id']; c['_name'] = r.get('name', ''); yield c
def by_id(param, fields=None):
    out = {}
    for c in rows(param, fields): out.setdefault(c['_id'], c)
    return out
def tables(param, key):
    t = collections.defaultdict(list)
    for c in rows(param):
        w = int(c['chanceWeight']); w = max(w, int(c.get('chanceWeight_dlc', -1)))   # AE: either mode's entries
        if w > 0: t[c['_id']].append((int(c[key]), w))
    return t

cw = by_id('EquipParamCustomWeapon')
wep = by_id('EquipParamWeapon', 'originEquipWep,swordArtsTableId,rarity')
shop = by_id('ShopLineupParam', 'equipId,equipType,eventFlag_forRelease,value')
SA = tables('SwordArtsTableParam', 'swordArtsId')
AE = tables('AttachEffectTableParam', 'attachEffectId')
MG = tables('MagicTableParam', 'magicId')
I = lambda c, k: int(c[k])

# weapon id -> bit mask, one bit per excluded affinity
EXCLUSIONS = DATA / 'excluded.json'
EXCL = {int(i): v for i, v in json.loads((DATA / 'excluded.json').read_text('utf-8')).items()}
assert len(EXCL) == 185, len(EXCL)


names_path = DATA / 'weapon-names.json'
if not names_path.is_file():
    sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit")); import portkit
    got = portkit.text_lookup(MSG, 'EquipParamWeapon', sorted(wep))
    json.dump({str(k): (got.get(k) or {}).get('WeaponName') for k in sorted(wep)}, open(names_path, 'w', encoding='utf-8'), ensure_ascii=False)
NAMES = {int(k): v for k, v in json.load(open(names_path, encoding='utf-8')).items()}



# Every merchant keeps its rows, prices, counters and the share of white / blue / purple among its weapon rows; within each
# colour the rows are spread evenly over the weapons it sold plus the droppable ones of that colour it lacked (a moved row
# sells a carrier the weapon already has in that family, else a new one from 930600200). The gold rows of the 普通／稀有村落／
# 大空洞 merchants (百智权杖) become purple rows: gold comes from the 传说 merchant's rows instead (Core RelicShop.inc
# kGoldChance), and that merchant gets the droppable gold weapons it lacked. Left out: hero weapons ([Hero] / [Special] rows:

NEW_BASE, NEW_MAX = 930600200, 930600999      # the checked slot band (ids/Check19 930600000..930600999), after the slots
SKIP = {9100000}
GOLD_FAM = 'legend'
DEEP_FAMS = {'deep', 'deeprare', 'deephollow', 'legend'}   # their carriers fill affix slots 4..6; the others' mostly don't
IT = collections.defaultdict(list)
for c in rows('ItemTableParam', 'itemCategory,itemId,chanceWeight'):
    if I(c, 'chanceWeight') > 0 and I(c, 'itemId') > 0: IT[c['_id']].append((I(c, 'itemCategory'), I(c, 'itemId')))
drop_cw = collections.defaultdict(set); walked = set()
def take(cat, i):
    if cat == 6 and i in cw: drop_cw[I(cw[i], 'targetWeaponId')].add(i)
    elif cat == 7 and i not in walked:
        walked.add(i)
        for cc, ii in IT.get(i, ()): take(cc, ii)
LOT_FIELDS = ','.join(f'{k}0{j}' for k in ('lotItemId', 'lotItemCategory', 'lotItemBasePoint') for j in range(1, 9))
for p in ('ItemLotParam_map', 'ItemLotParam_enemy'):
    for c in rows(p, LOT_FIELDS):
        for j in range(1, 9):
            if I(c, f'lotItemId0{j}') > 0 and I(c, f'lotItemBasePoint0{j}') > 0: take(I(c, f'lotItemCategory0{j}'), I(c, f'lotItemId0{j}'))
rar = lambda w: I(wep[w], 'rarity')
def source(w):   # what a new shop carrier copies: the weapon's own carrier (what drops use), else its plainest drop carrier
    if w in cw and I(cw[w], 'targetWeaponId') == w: return w
    cs = sorted(drop_cw[w], key=lambda c: (I(cw[c], 'weaponLevel'), c))
    return cs[0] if cs else None
droppable = {w for w in drop_cw if w in wep and NAMES.get(w) and w not in SKIP and source(w)
             and not wep[w]['_name'].startswith(('[Hero]', '[Special]'))}
fam_list = []
for lo, hi, name in FAMS:
    lst = [(rid, I(shop[rid], 'eventFlag_forRelease') - 90000, I(shop[rid], 'equipId')) for rid in range(lo, hi + 1)
           if rid in shop and I(shop[rid], 'equipType') == 6]
    fam_list.append((name, [(rid, s, c, I(cw[c], 'targetWeaponId')) for rid, s, c in lst]))
gold_rows_elsewhere = {w for name, lst in fam_list if name != GOLD_FAM for *_, w in lst if rar(w) == 3}
new_cw = {}            # (weapon, deep) -> id (numbered once all are known)
EDITS = {}             # shop row -> (carrier before, carrier after or (weapon, deep))
SPREAD = []
for name, lst in fam_list:
    by_col = collections.defaultdict(list)
    # the 传说 merchant's rows are all gold. 展翼大角 15110000 (vanilla gold, ported as
    # purple) held 33 of them at 98000; they go to gold weapons like the purple rows elsewhere that held gold.
    for it in lst: by_col[3 if name == GOLD_FAM else min(rar(it[3]), 2)].append(it)
    for col, items in sorted(by_col.items()):
        prices = {I(shop[rid], 'value') for rid, *_ in items}; assert len(prices) == 1, (name, col, prices)
        have = {w for *_, w in items if (rar(w) == 3) == (name == GOLD_FAM)}
        if name == GOLD_FAM: add = {w for w in droppable | gold_rows_elsewhere if rar(w) == 3} if col == 3 else set()
        else: add = {w for w in droppable if rar(w) == col}
        ws = sorted(have | add); R = len(items)
        cur = collections.defaultdict(list)
        for it in items: cur[it[3]].append(it)
        order = sorted(ws, key=lambda w: (-len(cur[w]), w))
        base, extra = divmod(R, len(ws)); assert base >= 1, (name, col, R, len(ws))
        target = {w: base + (k < extra) for k, w in enumerate(order)}
        own = {w: min(c for _, _, c, _ in cur[w]) for w in cur if cur[w]}   # the carrier a weapon's extra rows sell
        free = []
        for w in sorted(cur):   # rows over target go back: first where the weapon repeats within a set, then the highest row id
            keep = list(cur[w]); t = target.get(w, 0)
            while len(keep) > t:
                cnt = collections.Counter(s for _, s, _, _ in keep)
                it = max(keep, key=lambda x: (cnt[x[1]], x[0])); keep.remove(it); free.append(it)
            cur[w] = keep
        free.sort()
        in_set = {w: collections.Counter(s for _, s, _, _ in cur[w]) for w in ws}
        for w in order:
            for _ in range(target[w] - len(cur[w])):
                j = next((j for j, it in enumerate(free) if in_set[w][it[1]] == 0), 0)   # a set it isn't in yet, lowest row id
                rid, s, before, _ = free.pop(j); in_set[w][s] += 1
                if w in own: after = own[w]
                else: after = (w, name in DEEP_FAMS); new_cw.setdefault(after, None)
                EDITS[rid] = (before, after)
        assert not free, (name, col, len(free))
        SPREAD.append(dict(family=name, colour=col, rows=R, weapons=len(ws), added=len(add - have), perWeapon=[base, base + (extra > 0)]))
for k, key in enumerate(sorted(new_cw)): new_cw[key] = NEW_BASE + k
assert NEW_BASE + len(new_cw) - 1 <= NEW_MAX, len(new_cw)
NEW_SRC = {}
for (w, deep), cid in new_cw.items():
    src = source(w); c = dict(cw[src]); c['_id'] = cid; c['_name'] = f'[Relic shop] {"deep" if deep else "common"} {w}'; c['weaponLevel'] = 0
    if not deep:
        for k in (4, 5, 6): c[f'attachEffectTableId_{k}'] = -1
    assert cid not in cw; cw[cid] = c; NEW_SRC[cid] = (src, w, deep)
for rid, (before, after) in EDITS.items():
    if isinstance(after, tuple): after = new_cw[after]
    EDITS[rid] = (before, after); shop[rid] = dict(shop[rid], equipId=after)
EDITS = {rid: v for rid, v in EDITS.items() if v[0] != v[1]}

# ---- the shop's weapon rows and their carriers
fam_rows = []; carriers = set()
for lo, hi, name in FAMS:
    per = collections.Counter()
    for rid in range(lo, hi + 1):
        r = shop.get(rid)
        if not r or I(r, 'equipType') != 6: continue
        carriers.add(I(r, 'equipId'))
        rel = I(r, 'eventFlag_forRelease')
        per[rel if 90000 <= rel < 90100 else -1] += 1
    set_max = max((v for k, v in per.items() if k >= 0), default=0)
    assert per.get(-1, 0) == 0, (name, 'weapon rows outside the sets')
    fam_rows.append(set_max + (EXTRA_WEAPONS if set_max else 0))
missing = sorted(c for c in carriers if c not in cw); assert not missing, missing[:5]
slot_start = [sum(fam_rows[:k]) for k in range(len(FAMS))]
assert sum(fam_rows) <= SLOT_MAX, fam_rows

# ---- pools
pools = {}   # (param, table) -> index
pool_list = []
def pool(param, tid):
    k = (param, tid)
    if k not in pools: pools[k] = len(pool_list); pool_list.append(k)
    return pools[k]
T = {'sa': SA, 'ae': AE, 'mg': MG}
def entries(param, tid): return T[param].get(tid, []) if tid > 0 else []

weapons = sorted({I(cw[c], 'targetWeaponId') for c in carriers})
widx = {w: k for k, w in enumerate(weapons)}
by_weapon = collections.defaultdict(list)
for cid, c in cw.items(): by_weapon[I(c, 'targetWeaponId')].append(cid)
W_OUT = []
for w in weapons:
    root = cw.get(w)
    excl = EXCL.get(w, 0)
    aff = 0
    for n in range(1, 32):
        v = w + 100 * n
        if v in wep and wep[v]['_name'].startswith('[Universal Affinity') and NAMES.get(v) and not (excl >> n & 1):
            aff |= 1 << n
    root_sa = I(root, 'swordArtsTableId') if root else -1
    if not entries('sa', root_sa): root_sa = I(wep[w], 'swordArtsTableId') if w in wep else -1
    sa = []
    for n in range(0, 22):
        t = I(cw[w + 100 * n], 'swordArtsTableId') if n and (w + 100 * n) in cw and I(cw[w + 100 * n], 'targetWeaponId') == w else -1
        if not entries('sa', t): t = root_sa
        sa.append(pool('sa', t) if entries('sa', t) else -1)
    W_OUT.append(dict(id=w, aff=aff, sa=sa))

def slot_pool(param, cid, k, key):
    c = cw[cid]; w = I(c, 'targetWeaponId'); s = I(c, key)
    if s <= 0 or not entries(param, s): return -1                 # empty slot stays empty
    root = cw.get(w)
    if root and len(entries(param, I(root, key))) > 1: return pool(param, I(root, key))
    if len(entries(param, s)) > 1: return pool(param, s)          # its own pool, drawn once instead of on every open
    outcome = entries(param, s)[0][0]
    keys = [key] + [x for x in (([f'attachEffectTableId_{j}' for j in range(1, 7)]) if param == 'ae' else ['magicTableId_1', 'magicTableId_2']) if x != key]
    for kk in keys:   # another carrier of the same weapon with a pool holding this result (same slot first)
        for other in sorted(by_weapon[w]):
            t = I(cw[other], kk)
            if len(entries(param, t)) > 1 and any(o == outcome for o, _ in entries(param, t)): return pool(param, t)
    return -1
RECIPES = []
stat = collections.Counter()
for cid in sorted(carriers):
    ae = [slot_pool('ae', cid, k, f'attachEffectTableId_{k}') for k in range(1, 7)]
    mg = [slot_pool('mg', cid, k, f'magicTableId_{k}') for k in (1, 2)]
    RECIPES.append(dict(carrier=cid, weapon=widx[I(cw[cid], 'targetWeaponId')], ae=ae, mg=mg))
    stat['ae random'] += sum(1 for x in ae if x >= 0); stat['ae kept'] += sum(1 for k, x in enumerate(ae) if x < 0 and I(cw[cid], f'attachEffectTableId_{k + 1}') > 0)
    stat['mg random'] += sum(1 for x in mg if x >= 0); stat['mg kept'] += sum(1 for k, x in enumerate(mg) if x < 0 and I(cw[cid], f'magicTableId_{k + 1}') > 0)

# ---- single-result tables, one per outcome
outcomes = {p: sorted({o for (pp, t) in pool_list if pp == p for o, _ in entries(p, t)}) for p in ('sa', 'ae', 'mg')}
# the new carriers as rows: a table drawn again on every open becomes the single of its heaviest result (what the list
# shows if Core can't forge; otherwise Core rewrites them in the slot carrier anyway)
NEW_KEYS = [('sa', 'swordArtsTableId')] + [('ae', f'attachEffectTableId_{k}') for k in range(1, 7)] + [('mg', f'magicTableId_{k}') for k in (1, 2)]
def heaviest(param, t):
    e = entries(param, t)
    return max(e, key=lambda x: (x[1], -x[0]))[0] if len(e) > 1 else None
for cid in NEW_SRC:
    for p, key in NEW_KEYS:
        o = heaviest(p, I(cw[cid], key))
        if o is not None and o not in outcomes[p]: outcomes[p] = sorted(outcomes[p] + [o])
BASES = {'sa': (SA_BASE, SA_MAX), 'ae': (AE_BASE, AE_MAX), 'mg': (MG_BASE, MG_MAX)}
single = {}
# the tables keep their ids (data/shop-weapons/singles-v19.json); results new since then come after them
PIN = json.load(open(DATA / 'singles-v19.json', encoding='utf-8'))
for p, outs in outcomes.items():
    b, mx = BASES[p]
    for tid, o in PIN[p]: single[(p, o)] = tid
    nxt = max([b - 1] + [tid for tid, _ in PIN[p]]) + 1
    for o in outs:
        if (p, o) not in single: single[(p, o)] = nxt; nxt += 1
    assert nxt - b <= mx, (p, nxt - b)
outcomes = {p: sorted({o for (pp, o) in single if pp == p}, key=lambda o: single[(p, o)]) for p in outcomes}
NEW_ROWS = []
for cid in sorted(NEW_SRC):
    src, w, deep = NEW_SRC[cid]; c = cw[cid]
    over = {'weaponLevel': 0}
    for p, key in NEW_KEYS:
        o = heaviest(p, I(c, key)); over[key] = single[(p, o)] if o is not None else I(c, key)
    NEW_ROWS.append(dict(id=cid, source=src, weapon=w, deep=deep, pins={'targetWeaponId': w}, overrides=over,
                         name=f'[Relic shop] {"deep" if deep else "common"} {NAMES.get(w)}'))
ENTRIES = []; POOLS = []
for p, t in pool_list:
    e = entries(p, t)
    POOLS.append(dict(param=p, table=t, first=len(ENTRIES), count=len(e), total=sum(w for _, w in e)))
    ENTRIES += [(single[(p, o)], w) for o, w in e]

OUT.mkdir(exist_ok=True)
summary = dict(base=str(BASE), baseSha256=sha(BASE), excludedSha256=sha(EXCLUSIONS), affinityChance=AFFINITY_CHANCE,
               slots=dict(base=SLOT_BASE, perFamily={FAMS[k][2]: [slot_start[k], fam_rows[k]] for k in range(len(FAMS))}, total=sum(fam_rows)),
               singles={p: [[single[(p, o)], o] for o in outs] for p, outs in outcomes.items()},
               templates=TEMPLATE, carriers=len(carriers), weapons=len(weapons),
               weaponsWithAffinity=sum(1 for w in W_OUT if w['aff']), weaponsWithSkillPool=sum(1 for w in W_OUT if w['sa'][0] >= 0),
               pools=len(POOLS), entries=len(ENTRIES), stats=dict(stat),
               goldFamily=[k for k, f in enumerate(FAMS) if f[2] == GOLD_FAM][0], spread=SPREAD,
               newCarriers=NEW_ROWS, rowEdits=[[rid, b, a] for rid, (b, a) in sorted(EDITS.items())])
json.dump(summary, open(OUT / 'shop-weapons.json', 'w', encoding='utf-8'), ensure_ascii=False, indent=1)

# ---- header for Core (included by RelicShop.inc inside namespace relic_sys::shop)
L = ['// GENERATED by gen/build_shop_weapons.py — do not edit. 商店武器真随机：单结果表、货架武器格、各载体的抽法。',
     f'// base {BASE.parent.parent.name} regulation {sha(BASE)[:12]}; Excluded variants {sha(EXCLUSIONS)[:8]}',
     'namespace wpn {',
     f'inline constexpr int kSlotBase = {SLOT_BASE};',
     f'inline constexpr unsigned kSlotStart[8] = {{{", ".join(map(str, slot_start))}}}, kSlotCount[8] = {{{", ".join(map(str, fam_rows))}}};',
     f'inline constexpr unsigned kAffinityChance = {AFFINITY_CHANCE};',
     f'inline constexpr int kGoldFamily = {summary["goldFamily"]};   // 传说武器 rows of the 普通／稀有村落／大空洞 merchants come from here',
     'struct Entry { int table, weight; };',
     'inline constexpr Entry kEntries[] = {']
for k in range(0, len(ENTRIES), 8): L.append(' ' + ' '.join(f'{{{t},{w}}},' for t, w in ENTRIES[k:k + 8]))
L += ['};', 'struct Pool { unsigned first, count; int total; };', 'inline constexpr Pool kPools[] = {']
for k in range(0, len(POOLS), 8): L.append(' ' + ' '.join(f'{{{p["first"]},{p["count"]},{p["total"]}}},' for p in POOLS[k:k + 8]))
L += ['};', '// sa[n]: skill pool when the weapon is base + n*100 (n = 0: no 质变); aff bit n: that 质变 can be drawn; gold: 传说 (rarity 3)',
      'struct Weapon { int id; unsigned aff; short sa[22]; bool gold; };', 'inline constexpr Weapon kWeapons[] = {']
for w in W_OUT: L.append(f' {{{w["id"]},0x{w["aff"]:X}u,{{{",".join(map(str, w["sa"]))}}},{"true" if w["id"] in wep and rar(w["id"]) == 3 else "false"}}},')
L += ['};', '// ae / mg: the pool each slot draws from, -1 = keeps what the carrier has; sorted by carrier',
      'struct Recipe { int carrier; unsigned short weapon; short ae[6]; short mg[2]; };', 'inline constexpr Recipe kRecipes[] = {']
for r in RECIPES: L.append(f' {{{r["carrier"]},{r["weapon"]},{{{",".join(map(str, r["ae"]))}}},{{{",".join(map(str, r["mg"]))}}}}},')
L += ['};', '} // namespace wpn', '']
(OUT / 'RelicShopWeapons.generated.h').write_bytes('\r\n'.join(L).encode('utf-8'))
print('carriers', len(carriers), 'weapons', len(weapons), 'affinity', summary['weaponsWithAffinity'], 'skill pools', summary['weaponsWithSkillPool'],
      'slots', fam_rows, sum(fam_rows), 'pools', len(POOLS), 'entries', len(ENTRIES),
      'singles', {p: len(o) for p, o in outcomes.items()}, dict(stat))
print('v32 droppable', len(droppable), 'new carriers', len(NEW_ROWS), 'row edits', len(EDITS))
for s in SPREAD: print('  ', s)
