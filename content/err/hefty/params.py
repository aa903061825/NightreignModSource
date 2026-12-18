"""Hefty pots (15): EquipParamGoods + private VW + bullet/atk/status chains for scholar levels 1-3.

Scaling rules:
- Mechanics from ER (ERR for the ERR-only holy/sleep pots); each hefty row is transplanted onto its NR small-pot
  counterpart: a field the source changes between small and hefty takes the source hefty value, a field it leaves
  alone takes NR's small-pot value (NR's own small-pot edits carry over). Damage where NR rescaled the small pot:
  NR x (hefty / small); where the source small value is a 0/1 placeholder: max(hefty, NR small); then x ER's hefty /
  small scaling ratio at stat 50 (hefty/scaling.py; NR pots are fixed damage). AtkParam mapHitType always the source's.
- Bullet references, sfx and SpEffect slots stay the hefty's own. Statuses, target buildup = NR small x (ER hefty /
  small), L2 x1.15: poison / deadly poison (fetid) / rot only through NR rows the GF ailment module maps (its enemy
  stacking DoT 9909431 / 9909441, icon, co-op routing key on the source ID; an unmapped private row ran the bare native
  lifecycle on enemies), as one or two NR pot rows of the same family whose
  buildup sums to the target; frost uses NR's frost pot rows (ER ratio ~1.05); sleep / madness keep NR-compatible
  private copies (native chains, no GF routing). Hit radius never below NR's small pot. Every private bullet gets
  NR's damp bytes (bullet-damp-stuck).
- Scholar L2/L3 follow the counterpart's own NR upgrade: damage x (L2 / L1) of the small pot, status x1.15, NR's
  L3 extra sub-chain / extra SpEffects referenced as-is. Pots without an NR counterpart (rock, oil, frenzied) follow
  the integrated rock pot's physical progression (x1.5 / x1.731); dragonbolt follows the thunder pot.
- Rock / oil / frenzied have no NR L3 to reference: their mastery scatters six small bursts in NR's fire-pot L3 pattern
  (13030012), each a quarter of the L3 blast (damage, poise, stamina): rock shards (the integrated rock pot's burst
  98997006), oil splashes (ER small oil pot 300142, oil 20500380), frenzied flames (ER frenzied burst 527013, madness 40).
- NR's lingering status clouds of the small fetid/frost/poison/rot pots follow the hefty blast (L1/L2/L3 clouds), as
  private copies drawing the mist cut out of NR's small-pot burst FXRs (hefty/mist.py), ticking (hefty / small) times
  as often (NR's own tick bullets, damage and buildup rows).
Writes hefty/rows.json (PARAM_ROWS rows), hefty/ids.json (private and exact IDs), hefty/design.json (summary).
"""
import json, re, sys
from pathlib import Path

W = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(W / 'lib'))
sys.path.insert(0, str(W / 'hefty'))
import pr
import scaling

OUT = W / 'hefty'
REG = pr.BASE_REG
POOL = 16400000
T = {t: {g: pr.table(g, t) for g in ('base', 'er', 'err')} for t in ('Bullet', 'AtkParam_Pc', 'SpEffectParam', 'EquipParamWeapon', 'EquipParamGoods', 'AttackElementCorrectParam')}
DMG = ('atkPhys', 'atkMag', 'atkFire', 'atkThun', 'atkDark')
TAGS = {f'subCategory{i}' for i in range(1, 6)}
SPF = [f'spEffectId{i}' for i in range(5)]
REF = re.compile(r'(Id|ID|sfx|spEffect)')
DAMP = dict(damageDamp=0, spelDamageDamp=0, fireDamageDamp=0, thunderDamageDamp=0, staminaDamp=-128, knockbackDamp=-65)
PHYS = (390 / 260, 450 / 260)  # integrated rock pot 620: 988642031 -> 988642041 / 988642051
SHARD = 0.25
SCATTER = 13030012  # NR fire pot L3: six gravity shards, each spawning its HitBulletID where it lands
BURST = 988640301  # integrated rock pot blast (life 0.1, r 1): donor shape of the mastery bursts

# goods: src, cp goods (VW / text family), bullet cp map, atk cp map, ratios (L2, L3), scaled atks (None = all),
# statuses {source sp: (NR small donor or None, buildup field, L1 NR row or None, L2 NR row or None)},
# l3: list of (kind, bullet, target), clouds {bullet: (L1, L2, L3)}, extra L3 SpEffects {bullet: [...]}
POTS = {
    2000300: dict(key='fire', src='er', cp=300, bmap={210030000: 10030000, 210030001: 10030001},
                  amap={210030000: 10030000, 210030001: 10030001}, r=(390 / 230, 390 / 230),
                  l3=[('interval', 210030001, 13030012)]),
    2000310: dict(key='rock', src='er', cp=300, vw=830000, bmap={}, amap={210031000: 10030000, 210031001: 10030001}, r=PHYS,
                  scatter=dict(on=210031001, sfx=98997006, r=1.0)),
    2000320: dict(key='thunder', src='er', cp=320, bmap={210032000: 10032000, 210032001: 10032001},
                  amap={210032000: 10032000}, r=(402 / 260, 402 / 260), l3=[('interval', 210032001, 13032052)]),
    2000330: dict(key='fetid', src='er', cp=330, bmap={210033000: 10033000, 210033001: 10033001},
                  amap={210033000: 10033000, 210033001: 10033001}, r=(1, 1),
                  # deadly poison 500920 family: 154 + 177 = 331 (target 308), 154 + 200 = 354 (354)
                  status={20500330: dict(donor=500920, field='poizonAttackPower', small=3120, nr=([500920, 708300], [500920, 500431]))},
                  cloud={210033001: (10033002, 13033002, 13033012)}, l3sp={210033000: [708302], 210033001: [708302]}),
    2000340: dict(key='swarm', src='er', cp=340, bmap={210034000: 10034000, 210034001: 10034001, 210034002: 10034002, 210034003: 10034003},
                  amap={210034000: 10034000, 210034001: 10034001, 210034002: 10034002}, r=(1, 1),
                  status={3126: dict(fixed=(500931, 708311, 708311))}, add={210034000: (500930, 708310, 708310)},
                  l3=[('interval', 210034001, 13034015)]),
    2000350: dict(key='holy', src='err', cp=350, bmap={210035000: 10035000, 210035001: 10035001},
                  amap={210035000: 10035000, 210035001: 10035001}, r=(300 / 167, 300 / 167),
                  status={20500350: dict(fixed=(3200, 3200, 3200))}, drop={4601000},
                  l3=[('hit', 210035001, 13035012)], l3sp={210035001: [474, 46451]}),
    2000360: dict(key='frost', src='er', cp=360, bmap={210036000: 10036000, 210036001: 10036001},
                  amap={210036000: 10036000, 210036001: 10036001}, r=(1, 1),
                  status={20500360: dict(donor=500910, field='freezeAttackPower', small=500360, nr=([500910], [708330]))},
                  cloud={210036001: (10036002, 13036002, 13036012)}, l3=[('interval', 210036001, 13036014)]),
    2000370: dict(key='poison', src='er', cp=370, bmap={210037000: 10037000, 210037001: 10037001},
                  amap={210037000: 10037000, 210037001: 10037001}, r=(1, 1),
                  # poison 500900 family: 112 + 129 = 241 (target 224), 129 + 129 = 258 (258)
                  status={20500370: dict(donor=500900, field='poizonAttackPower', small=500370, nr=([500900, 708340], [708340, 708362]))},
                  cloud={210037001: (10037002, 13037002, 13037012)}, l3sp={210037000: [708342], 210037001: [708342]}),
    2000380: dict(key='oil', src='er', cp=300, vw=830000, bmap={}, amap={210038000: 10030000, 210038001: 10030001}, r=PHYS,
                  scatter=dict(on=210038001, sfx=300142, r=1.6, sp=[20500380])),
    2000600: dict(key='volcano', src='er', cp=600, bmap={210060000: 10060000, 210060001: 10060001},
                  amap={210060000: 10060000, 210060001: 10060001}, r=(36 / 25, 36 / 25),
                  l3=[('spawner', 210060000, (13060012, 13060013))]),
    2000620: dict(key='frenzied', src='er', cp=620, bmap={}, amap={210062000: 10030000, 210062001: 10030001}, r=PHYS,
                  scatter=dict(on=210062001, sfx=527013, r=1.5, sp=[(20500620, 'madnessAttackPower', 40)])),
    2000640: dict(key='sleep', src='err', cp=640, bmap={210064000: 10064000, 210064001: 10064001},
                  amap={210064000: 10064000}, r=(1, 1),
                  status={20500640: dict(donor=500950, field='sleepAttackPower', small=500640)}, drop={4601010},
                  l3=[('spawner', 210064000, (13064012, 13064013))]),
    2000660: dict(key='magic', src='er', cp=660, bmap={210066000: 10066000, 210066001: 10066001},
                  amap={210066000: 10066000, 210066001: 10066001}, r=(393 / 322, 393 / 322),
                  l3=[('hit', 210066001, 13066012)]),
    2000670: dict(key='rot', src='er', cp=670, bmap={210067000: 10067000, 210067001: 10067001},
                  amap={210067000: 10067000, 210067001: 10067001}, r=(1, 1),
                  # rot 500940 family: 129 + 20 = 149 (target 149), 175 (171)
                  status={20500670: dict(donor=500940, field='diseaseAttackPower', small=500670, nr=([708360, 500942], [500943]))},
                  cloud={210067001: (10067002, 13067002, 13067012)}, l3sp={210067000: [708362], 210067001: [708362, 708363]}),
    2000690: dict(key='dragonbolt', src='er', cp=320, vw=832000, bmap={210069000: 10032000, 210069001: 10032001},
                  # levels and mastery from the integrated red lightning pot 321 (988640000/100/200: 340 -> 500 -> 560);

                  # and sends 321's L3 ring (989927640: eight Ancient Dragons' Lightning Strike bolts 525532, each
                  # spreading three ways 525533)
                  amap={210069002: 10032000, 210069001: 10032001}, r=(500 / 340, 560 / 340), scaled={210069002},
                  l3=[('interval', 210069001, 989927680)]),
}
L2_STATUS = 1.15
# ER-format FXRs with models (fxr-er-format) converted to NR format under private IDs (hefty/fxr/work, fxr.mjs)
FXR_MAP = {int(k): v for k, v in json.loads((OUT / 'fxr/work/fxr/mapping.json').read_text()).items()}
SFXF = ('sfxId_Bullet', 'sfxId_Hit', 'sfxId_Flick')
# NR draws the small pots' lingering clouds inside their burst FXRs; hefty/mist.py cut those mist nodes out (private IDs)
MIST = {x['goods']: x['targetId'] for x in json.loads((OUT / 'fxr/mist/built.json').read_text())}

GF_AILMENT = W.parents[1] / 'native/GameplayFixes/modules/ailment/AilmentContract.generated.h'
_h = GF_AILMENT.read_text()
_a = _h.index('kMappings[]')
GF_MAPPED = {int(m) for m in re.findall(r'\{(\d+),\s*\d+,\s*[25]\}', _h[_a:_h.index('};', _a)])}


def src_chain(tag, root):
    B = T['Bullet'][tag]
    out, todo = {}, [root]
    while todo:
        i = todo.pop()
        if i <= 0 or i in out or i not in B:
            continue
        out[i] = dict(B[i])
        todo += [B[i][k] for k in ('HitBulletID', 'intervalCreateBulletId') if B[i][k] > 0]
    return out


rows, ids, design, notes = [], [], {}, []


def add_row(table, rid, donor, cells, label):
    base = T[table]['base'][donor]
    fields = [dict(field=f, after=v) for f, v in cells.items() if f in base and v != base[f]]
    rows.append(dict(table=table, rowId=rid, occurrence=0, allowedOccurrences=[0], operation='added', donor=REG,
                     donorRowId=donor, donorOccurrence=0, fields=fields))
    ids.append(dict(type=table, id=rid, label=label))


def transplant(h, scp, vcp, ncp, skip=()):
    """NR small row + the source's hefty-vs-small differences (fields both defs know). A field NR changed on its small
    pot (vanilla ER small != NR small: NR zeroed pot stat scaling, widened blasts) keeps NR's value; damage is
    rescaled separately. scp: the source mod's small row, vcp: vanilla ER's (the same for ER pots)."""
    out = dict(ncp)
    for f, v in ncp.items():
        if f not in h or f in skip or f not in scp:
            continue
        if h[f] != scp[f] and (f not in vcp or vcp[f] == v):
            out[f] = h[f]
    return out


def damage(hv, ev, nv):
    if ev == nv:
        return hv
    if ev > 1:
        return round(nv * hv / ev)
    return max(hv, nv)


for k, (goods, p) in enumerate(POTS.items()):
    blk = POOL + k * 100
    src = p['src']
    SB, SA, SS = T['Bullet'][src], T['AtkParam_Pc'][src], T['SpEffectParam'][src]
    NB, NA, NS = T['Bullet']['base'], T['AtkParam_Pc']['base'], T['SpEffectParam']['base']
    sg = T['EquipParamGoods'][src][goods]
    chain = src_chain(src, sg['refId_default'])
    order = sorted(chain)
    d = design[goods] = dict(key=p['key'], src=src, chain=order)

    # ---- attacks: L1 at the source IDs (ER pots) or private (ERR pots); L2/L3 private scaled copies
    atk_ids = sorted({c['atkId_Bullet'] for c in chain.values() if c['atkId_Bullet'] in p['amap']})
    atk_l1, atk_cells = {}, {}
    small_rows = [SA[x] if x in SA else T['AtkParam_Pc']['er'][x] for x in {p['amap'][a] for a in atk_ids}]
    small_dmg = {f: max(r[f] for r in small_rows) for f in DMG}
    k_ = scaling.factors(src, goods, small_dmg)
    for j, a in enumerate(atk_ids):
        cpa = p['amap'][a]
        h, e, n = SA[a], SA[cpa] if cpa in SA else T['AtkParam_Pc']['er'][cpa], NA[cpa]
        c = transplant(h, e, T['AtkParam_Pc']['er'].get(cpa, e), n, skip=TAGS | set(DMG))
        for f in DMG:
            c[f] = damage(h[f], e[f], n[f])
        # map collision is the mechanic's: NR split its small thunder pot into a thrown atk 10031999 (1) and a blast /
        # bolt atk 10032000 / 10032001 (2 = passes the map); the hefty thunder / dragonbolt pots share one ER atk
        # (1), took 2 from the blast row and fell through the ground
        c['mapHitType'] = h['mapHitType']
        # ER's hefty-vs-small scaling ratio at scaling.REF_STAT (NR pots are fixed damage); 0-2 are placeholders
        before = {f: c[f] for f in DMG if c[f] > 2}
        for f in before:
            c[f] = round(c[f] * k_[f])
        d.setdefault('scale', {})[a] = {f: dict(base=v, scaled=c[f], k=round(k_[f], 3)) for f, v in before.items()}
        atk_cells[a] = c
        atk_l1[a] = a if src == 'er' else blk + j
        assert atk_l1[a] not in NA, ('atk exists', atk_l1[a])
        add_row('AtkParam_Pc', atk_l1[a], cpa, c, f'{p["key"]} L1 atk {a}')
    scaled = p.get('scaled', set(atk_ids))
    atk_lv = {1: atk_l1}
    for lv, ratio in ((2, p['r'][0]), (3, p['r'][1])):
        m = atk_lv[lv] = {}
        for j, a in enumerate(atk_ids):
            if ratio == 1 or a not in scaled:
                m[a] = atk_l1[a]
                continue
            c = dict(atk_cells[a])
            for f in DMG:
                c[f] = round(c[f] * ratio)
            m[a] = blk + 30 * (lv - 1) + j
            add_row('AtkParam_Pc', m[a], p['amap'][a], c, f'{p["key"]} L{lv} atk {a}')
    d['atk'] = {lv: {a: dict(id=m[a], dmg={f: round(atk_cells[a][f] * (p['r'][lv - 2] if lv > 1 and a in scaled else 1))
                                            for f in DMG if atk_cells[a][f]}) for a in atk_ids} for lv, m in atk_lv.items()}

    # ---- statuses: NR rows (poison / rot: GF-mapped ones) or private NR-compatible copies (sleep, madness)
    st = {1: {}, 2: {}, 3: {}}
    tick = 1  # cloud tick rate x (ER hefty / small buildup)
    for j, (s, spec) in enumerate(sorted(p.get('status', {}).items())):
        if 'fixed' in spec:
            for lv in (1, 2, 3):
                st[lv][s] = spec['fixed'][lv - 1]
            continue
        f, dn = spec['field'], NS[spec['donor']]
        ratio = SS[s][f] / SS[spec['small']][f]
        v1 = round(dn[f] * ratio)
        v2 = round(v1 * L2_STATUS)
        if 'nr' in spec:
            tick = ratio
            sums = []
            for lv, rows_ in ((1, spec['nr'][0]), (2, spec['nr'][1])):
                for x in rows_:
                    assert NS[x]['stateInfo'] == dn['stateInfo'] and NS[x][f] > 0, (goods, x)
                    assert dn['stateInfo'] not in (2, 5) or x in GF_MAPPED, ('not GF-mapped', goods, x)
                st[lv][s] = list(rows_)
                sums.append(sum(NS[x][f] for x in rows_))
            st[3][s] = st[2][s]
            d.setdefault('status', {})[s] = dict(field=f, small=dn[f], ratio=round(ratio, 3), target=(v1, v2),
                                                 L1=dict(rows=spec['nr'][0], sum=sums[0]), L2=dict(rows=spec['nr'][1], sum=sums[1]))
            continue
        for lv, v in ((1, v1), (2, v2)):
            sid = blk + 80 + j + (10 if lv == 2 else 0)
            add_row('SpEffectParam', sid, spec['donor'], dict(dn, **{f: v}), f'{p["key"]} L{lv} {f} {v}')
            st[lv][s] = sid
        st[3][s] = st[2][s]
        d.setdefault('status', {})[s] = dict(field=f, small=dn[f], L1=v1, L2=v2)

    # ---- mastery scatter for pots without an NR L3 (shards -> small bursts, a quarter of the L3 blast each)
    l3 = list(p.get('l3', []))
    sc = p.get('scatter')
    if sc:
        a = chain[sc['on']]['atkId_Bullet']
        c = dict(atk_cells[a])
        lv3 = p['r'][1] if a in scaled else 1
        for f in DMG + ('atkSuperArmor', 'atkStam'):
            v = c[f] * (lv3 if f in DMG else 1) * SHARD
            c[f] = round(v) if isinstance(c[f], int) else round(v, 3)
        add_row('AtkParam_Pc', blk + 97, p['amap'][a], c, f'{p["key"]} L3 burst atk')
        sp = []
        for x in sc.get('sp', []):
            if isinstance(x, tuple):
                add_row('SpEffectParam', blk + 97, x[0], dict(NS[x[0]], **{x[1]: x[2]}), f'{p["key"]} L3 burst {x[1]} {x[2]}')
                sp.append(blk + 97)
            else:
                sp.append(x)
        burst = dict(NB[BURST], atkId_Bullet=blk + 97, sfxId_Bullet=FXR_MAP.get(sc['sfx'], sc['sfx']), hitRadius=sc['r'], **DAMP)
        for n, x in enumerate(sp):
            burst[SPF[n]] = x
        add_row('Bullet', blk + 97, BURST, burst, f'{p["key"]} L3 burst')
        add_row('Bullet', blk + 96, SCATTER, dict(NB[SCATTER], HitBulletID=blk + 97, **DAMP), f'{p["key"]} L3 scatter')
        l3.append(('interval', sc['on'], blk + 96))
        d['scatter'] = dict(bullet=blk + 96, burst=blk + 97, sfx=sc['sfx'], r=sc['r'], sp=sp,
                            dmg={f: c[f] for f in DMG + ('atkSuperArmor', 'atkStam') if c[f]})

    # ---- bullets per level
    roots = {}
    for lv in (1, 2, 3):
        want = {}
        for i in order:
            h = chain[i]
            if i in p['bmap']:
                cpb = p['bmap'][i]
                ecp = SB[cpb]
                c = transplant(h, ecp, T['Bullet']['er'].get(cpb, ecp), NB[cpb], skip={f for f in h if REF.search(f)})
                for f in h:
                    if REF.search(f) and f in c:
                        c[f] = h[f]
                c['hitRadius'] = max(c['hitRadius'], NB[cpb]['hitRadius'])
            elif i in NB:
                c = dict(NB[i])
            else:
                raise SystemExit(f'{goods}: bullet {i} has neither a counterpart nor a base row')
            if c['atkId_Bullet'] in atk_lv[lv]:
                c['atkId_Bullet'] = atk_lv[lv][c['atkId_Bullet']]
            for f in SFXF:
                c[f] = FXR_MAP.get(c[f], c[f])
            sp = []
            for f in SPF:
                v = c[f]
                if v <= 0 or v in p.get('drop', ()):
                    continue
                r_ = st[lv].get(v, v)
                sp += r_ if isinstance(r_, list) else [r_]
            if i in p.get('add', {}):
                sp.insert(0, p['add'][i][lv - 1])
            if lv == 3:
                sp += p.get('l3sp', {}).get(i, [])
            assert len(sp) <= 5, (goods, i, sp)
            if sp != [c[f] for f in SPF if c[f] > 0]:
                for n, f in enumerate(SPF):
                    c[f] = sp[n] if n < len(sp) else -1
            if i in p.get('cloud', {}):
                # private copy of NR's cloud bullet carrying the mist (NR's own cloud rows draw nothing)
                assert c['HitBulletID'] <= 0, (goods, i)
                cb, cid = p['cloud'][i][lv - 1], blk + 90 + lv - 1
                cc = dict(NB[cb], sfxId_Bullet=MIST[goods], **DAMP)
                for f_ in ('intervalCreateTimeMin', 'intervalCreateTimeMax'):
                    cc[f_] = round(NB[cb][f_] / tick, 3)
                add_row('Bullet', cid, cb, cc, f'{p["key"]} L{lv} cloud {cb} + mist, tick {cc["intervalCreateTimeMin"]}')
                d.setdefault('cloud', {})[lv] = dict(id=cid, tick=cc['intervalCreateTimeMin'], child=cc['intervalCreateBulletId'])
                c['HitBulletID'] = cid
            if lv == 3:
                for kind, b, target in l3:
                    if b != i:
                        continue
                    if kind == 'interval':
                        assert c['intervalCreateBulletId'] <= 0, (goods, i)
                        c.update(intervalCreateBulletId=target, intervalCreateTimeMin=0.09, intervalCreateTimeMax=0.09,
                                 life=max(c['life'], 0.17))
                    elif kind == 'hit':
                        assert c['HitBulletID'] <= 0, (goods, i)
                        c['HitBulletID'] = target
            want[i] = c
        # copy-on-change, then ancestors of copies
        copy = {i for i in order if i not in NB or any(want[i][f] != NB[i][f] for f in want[i] if f in NB[i])}
        if lv > 1:
            copy |= {i for i in order if any(want[i][f] != want_l1[i][f] for f in want[i])}
        if lv == 3:
            copy |= {b for kind, b, _ in l3 if kind == 'spawner'}
        changed = True
        while changed:
            changed = False
            for i in order:
                if i not in copy and any(want[i][f] in copy for f in ('HitBulletID', 'intervalCreateBulletId')):
                    copy.add(i)
                    changed = True
        new = {i: blk + 30 * (lv - 1) + j for j, i in enumerate(order) if i in copy}
        for i in order:
            c = want[i]
            for f in ('HitBulletID', 'intervalCreateBulletId'):
                if c[f] in new:
                    c[f] = new[c[f]]
        if lv == 3:
            for kind, b, (spawner, extra) in [x for x in l3 if x[0] == 'spawner']:
                # NR's own pattern (13060012 / 13064012): a short bullet between the impact and its hit child
                sid = blk + 95
                sc = dict(NB[spawner], HitBulletID=want[b]['HitBulletID'], intervalCreateBulletId=extra, **DAMP)
                add_row('Bullet', sid, spawner, sc, f'{p["key"]} L3 spawner')
                want[b]['HitBulletID'] = sid
        for i in order:
            if i in new:
                c = dict(want[i], **DAMP)
                donor = i if i in NB else p['bmap'][i]
                add_row('Bullet', new[i], donor, c, f'{p["key"]} L{lv} bullet {i}')
        roots[lv] = new.get(sg['refId_default'], sg['refId_default'])
        if lv == 1:
            want_l1 = want
        d[f'L{lv}'] = {i: dict(id=new.get(i, i), atk=want[i]['atkId_Bullet'], sp=[want[i][f] for f in SPF if want[i][f] > 0],
                              hit=want[i]['HitBulletID'], interval=want[i]['intervalCreateBulletId'], r=want[i]['hitRadius'],
                              life=want[i]['life']) for i in order}
    d['roots'] = roots

    # ---- virtual weapon: NR small VW + the source's hefty-vs-small differences
    NW, EW = T['EquipParamWeapon']['base'], T['EquipParamWeapon'][src]
    cpvw = p.get('vw') or T['EquipParamGoods']['base'][p['cp']]['refVirtualWepId']
    c = dict(NW[cpvw])
    hv, ev = EW.get(sg['refVirtualWepId']), EW.get(T['EquipParamGoods']['er'].get(p['cp'], {}).get('refVirtualWepId', -1))
    if src == 'er' and hv and ev:
        c = transplant(hv, ev, ev, NW[cpvw], skip={'weight', 'throwAtkRate'})
        if c['attackElementCorrectId'] not in T['AttackElementCorrectParam']['base']:
            c['attackElementCorrectId'] = NW[cpvw]['attackElementCorrectId']
    vw = blk + 99
    add_row('EquipParamWeapon', vw, cpvw, c, f'{p["key"]} virtual weapon')
    d['vw'] = dict(id=vw, donor=cpvw, diff={f: (NW[cpvw][f], c[f]) for f in c if c[f] != NW[cpvw][f]})

    # ---- goods row (donor: the integrated hefty ghostflame pot 2000650)
    G = T['EquipParamGoods']['base']
    gd = dict(G[2000650])
    gd.update(refId_default=roots[1], level2RefId=roots[2], level3RefId=roots[3], refId_1=-1, level2RefId_1=-1, level3RefId_1=-1,
              refVirtualWepId=vw, castSfxId=FXR_MAP.get(sg['castSfxId'], sg['castSfxId']), sfxVariationId=sg['sfxVariationId'], iconId=sg['iconId'],
              sortId=sg['sortId'], goodsUseAnim=64, consumeMP=0, rarity=2)
    assert goods not in G
    add_row('EquipParamGoods', goods, 2000650, gd, f'{p["key"]} hefty pot')
    d['goods'] = {f: gd[f] for f in ('refId_default', 'level2RefId', 'level3RefId', 'refVirtualWepId', 'castSfxId', 'sfxVariationId', 'iconId', 'sortId')}

# sortIds must not collide with an existing goods row
sorts = {}
for i, c in T['EquipParamGoods']['base'].items():
    sorts.setdefault(c['sortId'], []).append(i)
clash = {g: sorts[design[g]['goods']['sortId']] for g in design if design[g]['goods']['sortId'] in sorts}
if clash:
    notes.append(f'sortId shared with existing goods: {clash}')
# every poison / rot buildup a hefty bullet applies must be a source row the GF ailment module routes
NSP = T['SpEffectParam']['base']
unmapped = sorted({(g, x) for g, d in design.items() for lv in (1, 2, 3) for b in d[f'L{lv}'].values() for x in b['sp']
                   if x in NSP and NSP[x]['stateInfo'] in (2, 5) and max(NSP[x]['poizonAttackPower'], NSP[x]['diseaseAttackPower']) > 0
                   and x not in GF_MAPPED})
private_ailment = [r['rowId'] for r in rows if r['table'] == 'SpEffectParam' and NSP[r['donorRowId']]['stateInfo'] in (2, 5)]
assert not unmapped and not private_ailment, (unmapped, private_ailment)
ids_by = {}
for x in ids:
    ids_by.setdefault((x['type'], x['id']), []).append(x['label'])
dup = {k: v for k, v in ids_by.items() if len(v) > 1}
assert not dup, dup
(OUT / 'rows.json').write_text(json.dumps(rows, ensure_ascii=False, indent=1), encoding='utf-8')
(OUT / 'ids.json').write_text(json.dumps(ids, ensure_ascii=False, indent=1), encoding='utf-8')
(OUT / 'design.json').write_text(json.dumps(design, ensure_ascii=False, indent=1, default=str), encoding='utf-8')
from collections import Counter
print('ROWS', len(rows), Counter(r['table'] for r in rows), 'NOTES', notes)
