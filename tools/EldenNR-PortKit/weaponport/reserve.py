"""reserve: one Reserve request for the whole batch, derived from batch.json + closure + donors.

Weapon IDs (+ every affinity offset the donor has), CustomWeapon carriers at the donor's offsets, art tables,
private PARAM pools sized from the closure, one TAE group per weapon inside a000-a999, Behavior ranges per
private variation, owners of the unused DebugNN behavior variables used as routes, the dlc01 FXR / binder-member
blocks and audio blocks.
All derived numbers follow the batch's `pool` (e.g. 15600000): variation = pool//1000 + slot,
FXR members pool//1000 and 400000+pool//1000, audio 3200000000+pool.
"""
from __future__ import annotations

import collections

from core import P, load, save

PRIVATE_TABLES = ['AtkParam_Pc', 'SpEffectParam', 'Bullet', 'SpEffectVfxParam', 'AttachEffectParam', 'SwordArtsParam',
                  'ToughnessParam']
HANDS = ['Right', 'Left', 'Both', 'Skill']


def target_id(w):
    return w.get('target') or w['source']


def private_counts(b):
    closure = load(b.work / 'closure.json')
    need = collections.Counter(r['param'] for r in closure['rows'] if r.get('needsPrivateId'))
    # Behavior judges, TAE-event SpEffects and enlarged closures come later (plan); keep generous headroom.
    # melee-a  sizes for 5 weapons, per weapon (the merged 10-weapon melee-a of  needed more than 500 Atk)
    n = len(b.weapons)
    floor = {'AtkParam_Pc': 100 * n, 'SpEffectParam': 30 * n, 'Bullet': 12 * n, 'SpEffectVfxParam': 8 * n}
    # batch.json privateCounts: a source that edited most of the class's attack rows (ERTE Friede scythe  >100 Atk)
    floor.update(b.cfg.get('privateCounts', {}))
    return {t: max(floor.get(t, 10), int(need.get(t, 0) * 1.5) + 20) for t in PRIVATE_TABLES}


def donor_offsets(b, donor, rarity=None):
    """(weapon offsets, carrier offsets) the port must ship: the same majority rule as PortKit's
    affinity-variants / carrier-offsets gates (class mates of the donor's wepType; base weapons of the port's rarity,
    batch.json `rarity` or the donor's: gold has no cursed +5000 carriers). Params fill a variant the donor lacks from
    the donor's base row, a carrier from a same-rarity peer."""
    memo = b.__dict__.setdefault('_offsets', {})
    if (donor, rarity) in memo:
        return memo[donor, rarity]
    nrw = b.table('nr', 'EquipParamWeapon')
    cw = b.table('nr', 'EquipParamCustomWeapon')
    d = nrw[donor]['cells']
    bases = {i: r['cells'] for i, r in nrw.items() if i % 10000 == 0 and i < 50000000}
    mates = [i for i, c in bases.items() if c.get('wepType') == d.get('wepType')]
    want = collections.Counter(o for i in mates for o in range(100, 10000, 100) if i + o in nrw)
    weapon = [0] + sorted(o for o, n in want.items() if n * 2 >= len(mates))
    carriers = collections.defaultdict(set)
    for i, r in cw.items():
        t = r['cells'].get('targetWeaponId')
        if t in bases and 0 <= i - t < 10000:
            carriers[t].add(i - t)
    r = d.get('rarity') if rarity is None else rarity
    peers = [t for t in carriers if bases[t].get('rarity') == r]
    want = collections.Counter(o for t in peers for o in carriers[t])
    carrier = sorted(o for o, n in want.items() if n * 2 >= len(peers)) or sorted(carriers.get(donor, ()))
    memo[donor, rarity] = weapon, carrier
    return memo[donor, rarity]


def hero_variation(b, w):
    """The donor's heroBehaviorVariationID when the weapon changes its attacks per judge (trail.reach, artDamage).
    The hero of the donor's class (heroID: the Guardian on halberds) takes that variation's judges first and the
    weapon's own variation only for judges it lacks (exe 0x140668b30, revenant-attack-diagnosis ), so those
    changes need a private copy of it (melee-a 花蕾刀's light reached for every hero but the Guardian, whose
    105/180/185/... resolved to the native halberd rows of variation 1850)."""
    if not (w.get('artDamage') or ((w.get('pathBullets') or {}).get('trail') or {}).get('reach')):
        return None
    memo = b.__dict__.setdefault('_donors', {})
    if w['donor'] not in memo:
        memo[w['donor']] = b.table('nr', 'EquipParamWeapon', str(w['donor']))[w['donor']]['cells']
    c = memo[w['donor']]
    hv = c.get('heroBehaviorVariationID', -1)
    return hv if c.get('heroID', 0) > 0 and 0 <= hv <= 99999 else None


def hero_families(b, w):
    """Behavior families (1e8 steps) the donor's hero variation has rows in; params copies them all."""
    hv = hero_variation(b, w)
    if hv is None:
        return []
    beh = b.__dict__.get('_nrbeh')
    if beh is None:
        beh = b.__dict__['_nrbeh'] = {r['id'] for r in b.table_rows('nr', 'BehaviorParam_PC')}
    return [f for f in range(1, 10) if any(f * 100000000 + hv * 1000 + j in beh for j in range(1000))]


def requests(b):
    pool = int(b.cfg['pool'])
    reqs = []

    def req(rid, t, **kw):
        reqs.append(dict(requestId=rid, type=t, physicalPath=kw.pop('physicalPath', 'regulation.bin'), **kw))

    for w in b.weapons:
        i = target_id(w)
        woff, coff = donor_offsets(b, w['donor'], w.get('rarity'))
        for off in woff:
            req(f'weapon-{i + off}', 'EquipParamWeapon', id=i + off, action='reserve')
        for off in coff:
            req(f'carrier-{i + off}', 'EquipParamCustomWeapon', id=i + off, action='reserve')
        if not w.get('donorArtPool'):  # no art of its own: the donor's NR art pool rolls (shields)
            req(f'arttable-{i}', 'SwordArtsTableParam', id=i, action='reserve')
    block = f'{pool}-{pool + 9999}'
    for r in b.cfg.get('reinforceRows', []):
        req(f"reinforce-{r['id']}", 'ReinforceParamWeapon', id=int(r['id']), action='reserve')
    for r in b.cfg.get('calcCorrectRows', []):
        req(f"curve-{r['id']}", 'CalcCorrectGraph', id=int(r['id']), action='reserve')
    for t, count in private_counts(b).items():
        req('private-' + t, t, range=block, count=count, action='allocate')
    # A task first built before a family block existed (melee E: 4/6 blocks came rebuilt on a new base )
    # already owns exact Prepare-derived rows inside it; the block request collides with its own records
    # (ID_OCCUPIED_REQUIRES_FULL_CLOSURE_RECONCILIATION), so that block stays member-by-member as before.
    fp = P / '_pending-merges/footprints' / f'{b.task}.json'
    own = [x['start'] for x in (load(fp).get('idReservations', []) if fp.exists() else [])
           if x.get('namespace') == 'BehaviorParam_PC' and x.get('state') == 'RESERVED'
           and str(x.get('requestId', '')).startswith('actual-')]
    for k, w in enumerate(b.weapons):
        if w.get('nativeMoveset') and w.get('nrArt'):
            continue  # plan.py noPrivateTae: NR's own moves and art, no private group or variation
        # a000-a999 only (tae-group-range). Untyped legacy coordination records hold 101/621/781/783, and any range
        # containing them stays UNVERIFIED (ID_INVENTORY_SCOPE_UNRESOLVED, ); melee-a got 217-229 inside 211-599.
        req(f'action-{k}', 'PlayerAction', physicalPath='chr/c0000.anibnd.dcx', range=b.cfg.get('actionRange', '211-599'), count=1,
            action='allocate')
        var = pool // 1000 + k
        # 4/7: judges 4xxx/7xxx of private arts (shields Moore's charge a924 4600-4615, 7198/7208);
        # 9: charged-affix rows 900000000+V*1000 (melee-d )
        for fam in (1, 2, 3, 4, 6, 7, 9):
            lo = fam * 100000000 + var * 1000
            if any(lo <= x <= lo + 999 for x in own):
                continue
            req(f'behavior-{k}-{fam}', 'BehaviorParam_PC', range=f'{lo}-{lo + 999}', action='reserve')
        for fam in hero_families(b, w):
            lo = fam * 100000000 + (var + 10) * 1000
            req(f'behavior-{k}-hero-{fam}', 'BehaviorParam_PC', range=f'{lo}-{lo + 999}', action='reserve')
    req('private-fxr', 'FXR', physicalPath='sfx/sfxbnd_commoneffects_dlc01.ffxbnd.dcx', range=f'{pool + 10000}-{pool + 19999}',
        count=100, action='allocate')
    # Members inside these blocks are only defined in Prepare, not reserved again: an exact request overlapping the
    # task's own block stops with ID_OCCUPIED_REQUIRES_FULL_CLOSURE_RECONCILIATION (assemble.py, melee-a )
    m = pool // 1000
    for lo in (m, 400000 + m):
        req(f'private-fxr-members-{lo}', 'BinderMember', physicalPath='sfx/sfxbnd_commoneffects_dlc01.ffxbnd.dcx',
            range=f'{lo}-{lo + 99}', action='reserve')
    a = 3200000000 + pool
    req('private-audio-WwiseHIRC', 'WwiseHIRC', physicalPath='sd/cs_main.bnk', range=f'{a}-{a + 999}', count=800, action='allocate')
    req('private-audio-WEM', 'WEM', physicalPath='sd/cs_main.bnk', range=f'{a + 3000}-{a + 3999}', count=300, action='allocate')
    return reqs


def variables(b):
    """Route/speed variables on unused native DebugNN symbols of the frozen graph (no consumer, not in the base
    HKS). New VariableNameId names stop Prepare with SHARED_NAME_ID_TARGET_SYMBOL_DIFFERS since the 857+ table
    drifted from old footprints (Debug11 through Debug18 are already assigned). They are retyped to the
    NRCurvedArtRoute int template (runtime.py)."""
    import re
    cs = load(b.work / 'source/debug-consumers.json')
    hks = b.effective('action/script/c0000.hks').read_text('utf-8-sig')
    # DebugPrint(N)/IncNum(N) build the name at run time and write a vector: retyping that slot breaks the
    # caller's state (beta6 IsEnableNextAttack wrote Debug03-05)
    written = {f'Debug{int(n):02d}' for n in re.findall(r'\b(?:DebugPrint|IncNum)\s*\(\s*(\d+)', hks)}
    free = [v['Name'] for v in cs['Selected'] if not v['Consumers'] and not v['StateMachineSyncConsumers']
            and v['Name'] not in written and not re.search(r'\b' + v['Name'] + r'\b', hks)]
    # int roles only: retype-unused-variables takes signed-integer templates; a playback speed reuses an existing
    # real variable (runtime.py, batch.json speed.variable)
    roles = [h.lower() for h in HANDS] + list(dict.fromkeys(b.cfg.get('extraVariables', [])))
    skip = set(b.cfg.get('skipDebugVariables', []))
    free = [n for n in free if n not in skip]
    if len(free) < len(roles):
        raise SystemExit(f'空闲 Debug 变量只有 {free}，需要 {len(roles)} 个')
    # Debug15+ first (melee-a  used 15-19); Debug01-10 are the first a native update would start using
    # then routeVariableCandidates in batch order
    extra = b.cfg.get('routeVariableCandidates', [])
    rank = lambda n: ((2, extra.index(n)) if n in extra else (int(int(n[5:]) < 15), int(n[5:])))
    chosen = dict(zip(roles, sorted(free, key=rank)))
    owners = [f'BEHAVIOR_VARIABLE:chr/c0000.behbnd.dcx:7000500:{n}' for n in chosen.values()]
    save(b.work / 'variables.json', dict(sourceGraphSha256=cs['InputSha256'], roles=chosen, plannedOwners=owners))
    return owners


def reserve(b):
    reqs = requests(b)
    save(b.work / 'id-request.json', dict(requests=reqs, plannedOwners=variables(b)))
    if b.cfg.get('dryRun'):
        print('RESERVE_REQUEST', len(reqs), 'dry run')
        return
    if not (b.work / 'reserve-report.json').is_file():
        raise SystemExit('Review id-request.json and provide reserve-report.json before proceeding')
    r = load(b.work / 'reserve-report.json')
    bad = [(x['requestId'], x['status'], x.get('reason')) for x in r['results']
           if x['status'] not in ('RESERVED', 'ALLOCATED', 'REUSED', 'AVAILABLE')]
    print('RESERVE', r['status'], 'problems', bad[:12])
    if r['status'] != 'PASS':
        # the report is the stage marker: a failed one must not make `all` skip Reserve next time
        (b.work / 'reserve-report.json').replace(b.work / 'reserve-report.failed.json')
        raise SystemExit('Reserve 未通过：被占用的武器 ID 在 batch.json 给该武器写 target；Debug 变量被别的任务占用就写进 '
                         'skipDebugVariables；其它按报告改 pool 或范围')
