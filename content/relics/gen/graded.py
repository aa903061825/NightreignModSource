# lines that did not move with grade now take the previous per-grade values (r21_data.py V20).


# exec'd by build_catalog.py after everything else (same namespace), before the summary.
#
# 有条件攻击 -> 相加: Core adds the copies' values (kVal2 at each relic's grade) and puts on the chain copy of the largest
#   total <= that sum (Cond.totOff / nTot, kCondTot). One chain copy per reachable total; its rows keep their id layout (runs
#   of adjacent ids stay adjacent: 303's stages step +1) and refs inside the chain (incl. accumuOverFireId) point at the copies.
#   Only rows the roots reach by a ref are copied: the vanilla +1 / +2 / Scholar variants next to a root are not part of it.
# 回复／减伤 -> one chain copy per grade, Core keeps the highest grade's (不叠加, as before).
# 切换武器提升物攻 / 自身祷告: their payloads are put on by the weapon-switch TAE (7035901) / Magic slot 10 (7037001), never by a
#   copy, so their copies never did anything: plain natives now (不叠加, the truth). 防御成功回血 was already native.
#
# Ids: the old per-copy clones of these lines (and of 发动绝招时攻击力, unused, and the vicinity listeners) are
# freed and reused first (holes); the rest goes on after the last row. Nothing outside the Core header used those ids.
V20_COND = {   # fid: (rows copied per total, roots, the value the chain's top rate row carries)
    'NF-7006600': ([7006600], [7006600], 6),
    'NF-6260000': ([7260000], [7260000], 10), 'NF-6260300': ([7260300], [7260300], 10), 'NF-6260400': ([7260400], [7260400], 10),
    'NF-6040100': ([7040100], [7040100], 18),
    'NF-7040000': ([7040000], [7040000], 15),
    'NF-7040200': ([7040200], [7040200], 18),
    'NF-7006700': ([7006700], [7006700], 15),
    'NF-10001': ([7032200, 7032201, 7032202], [7032200], 15),
    'NF-6600000': ([7260802, 7260803, 7600000, 7600001, 7600100, 7600101], [7600000, 7600100, 7260802], 12),
    'NF-7035800': ([7035800], [7035800], 10),

    # 7037600/01/02 (each counts to its own accumuOverVal 17/30/45 and fires its stage); only the first was put on.
    'NF-7037600': (list(range(7037600, 7037607)), [7037600, 7037601, 7037602], 9),
    'NF-finisher-attack': ([7036900, 7036901], [7036900], 16),
}
SKILLULT_ID = 'NF-skill-ultimate-damage'
TO_NATIVE = {'NF-10002': [7035900], 'NF-self-prayer-attack': [7037000]}
REF_V20 = re.compile(r'(SpEffect|spEffect|Occurrence|replace|applyId|accumuOverFireId)')

# ---------------------------------------------------------------- holes
_old = set()
for fid in list(V20_COND) + list(TO_NATIVE) + ['NF-ultimate-attack']:
    _old |= set(COND.get(fid, {}).get('made', ()))
_su = COND[SKILLULT_ID]
_old |= set(_su['roots']) | {x for v in _su['clones'].values() for x in v}
_vic = LINE['NF-7260900']['effect']['variants'][0]['sp'][1][1:]     # the previous five vicinity listeners
assert len(_vic) == 5; _old |= set(_vic)
_n_old = sum(len(COND[f]['closure']) * 5 for f in list(V20_COND) + list(TO_NATIVE) + ['NF-ultimate-attack']) + 12 + 5
assert len(_old) == _n_old, (len(_old), _n_old)
_kept = len(rows)
rows[:] = [o for o in rows if not (o['targetParam'] == 'SpEffectParam' and o['targetRowId'] in _old)]
assert _kept - len(rows) == len(_old)
HOLE_RUNS = []
for i in sorted(_old):
    if HOLE_RUNS and HOLE_RUNS[-1][0] + HOLE_RUNS[-1][1] == i: HOLE_RUNS[-1][1] += 1
    else: HOLE_RUNS.append([i, 1])
HOLES_FREED = len(_old)

def take(n):
    """n adjacent ids: the first hole run long enough, else the end of the band."""
    for r in HOLE_RUNS:
        if r[1] >= n:
            s = r[0]; r[0] += n; r[1] -= n
            return s
    return alloc(n)

def clone_chain(chain, label, over_fn):
    """Copy `chain` keeping runs of adjacent ids adjacent; refs between its rows point at the copies. -> {src: copy}"""
    runs = []
    for i in sorted(chain):
        if runs and runs[-1][-1] + 1 == i: runs[-1].append(i)
        else: runs.append([i])
    m = {}
    for r in runs:
        b = take(len(r))
        for k, i in enumerate(r): m[i] = b + k
    for i in chain:
        f = fields(i); over = {}
        for k, x in f.items():
            if isinstance(x, int) and x in m and REF_V20.search(k) and 'Text' not in k: over[k] = m[x]
        over.update(over_fn(i, f))
        clone(i, m[i], f'[Relic] {rowname(i)[:40]} {label}', over)
    return m

# ---------------------------------------------------------------- 有条件攻击: one chain copy per reachable total (相加)
V20_ROWS = {}
for e in cat_lines:
    fid = e['id']
    if fid not in V20_COND and fid != SKILLULT_ID: continue
    vals = LEGACY_VALUES.get(fid) or e['values']; assert vals and len(vals) == 6 and None not in vals, fid   # old layout
    # a 特色 counts once (Core: best copy), so it needs only its own six values; integer ladders
    # would otherwise blow the reachable sums past the 8979 band
    totals = sorted(set(vals)) if e['slot'] == 0 else reachable(vals)
    by_total = []
    if fid == SKILLULT_ID:
        roots = [7006700, 7006700]
        for t in totals:
            b = take(2); r = {a: round(1 + t / 100, 6) for a in ATK}
            clone(7006700, b, f'[Relic] 技艺伤害 +{t:g}', dict(magicSubCategoryChange1=122, magicSubCategoryChange2=0, **r))
            clone(7006700, b + 1, f'[Relic] 绝招伤害 +{t:g}', dict(magicSubCategoryChange1=123, magicSubCategoryChange2=0, **r))
            by_total.append([b, b + 1])
    else:
        chain, roots, base_v = V20_COND[fid]
        top = max(fields(i).get(a, 1) for i in chain for a in ATK)
        assert abs((top - 1) * 100 - base_v) < 0.01, (fid, top, base_v)
        for t in totals:
            m = clone_chain(chain, f'+{t:g}', lambda i, f, t=t, b=base_v: {a: round(1 + (f[a] - 1) * t / b, 6) for a in ATK if f.get(a, 1) > 1.0001})
            by_total.append([m[r] for r in roots])
    e['effect'] = dict(type='cond', roots=roots, clones={}, stacks=True, totals=totals, byTotal=by_total)
    V20_ROWS[fid] = sum(len(x) for x in by_total) if fid == SKILLULT_ID else len(totals) * len(V20_COND[fid][0])

for fid, roots in TO_NATIVE.items():
    LINE[fid]['effect'] = dict(type='native', variants=[dict(label='', sp={g: list(roots) for g in range(1, 7)})])
SELF_BUFF_ROOTS = list(TO_NATIVE['NF-self-prayer-attack'])

# ---------------------------------------------------------------- 回复／减伤: one chain copy per grade (不叠加)
GN = 'I II III IV V VI'.split()
def per_grade(fid, chain, roots, fn, extra=None, also=(), vals=None):   # vals: the rows' values when the line now shows others
    e = LINE[fid]; vals = vals or e['values']; assert vals and len(vals) == 6 and None not in vals, fid
    sp = {}
    for g in range(1, 7):
        v = vals[g - 1]
        m = clone_chain(chain, f'{GN[g - 1]} {v:g}', lambda i, f, v=v, g=g: fn(i, f, v, g))
        if extra: extra(g, v, m)
        sp[g] = [m[r] for r in roots] + list(also)
    e['effect'] = dict(type='native', variants=[dict(label='', sp=sp)])
    V20_ROWS[fid] = 6 * len(chain)

CUT8 = PHYS_CUT + ELEM_CUT
per_grade('NF-passive-hp', [7001100], [7001100], lambda i, f, v, g: {'changeHpRate': -v})
per_grade('NF-passive-fp', [7006500], [7006500], lambda i, f, v, g: {'changeMpRate': -v})
# 命中回血 + 命中回专注 (their values, a chain
# copy per grade) + the game's own 连续攻击回血 7036010 (3%) and 连续攻击回专注 7036000 (5%); NF-hit-fp itself is out of the pool
e = LINE['NF-hit-hp']; _hp, _fp = e['allValues']['每次命中恢复血量上限 %'], e['allValues']['每次命中恢复专注值上限 %']; sp = {}
for g in range(1, 7):
    h, p = _hp[g - 1], _fp[g - 1]
    mh = clone_chain([8600100, 8600105], f'{GN[g - 1]} {h:g}', lambda i, f, h=h: {'changeHpRate': -h} if i == 8600105 else {})
    mp = clone_chain([8600200, 8600205], f'{GN[g - 1]} {p:g}', lambda i, f, p=p: {'changeMpRate': -p} if i == 8600205 else {})
    sp[g] = [mh[8600100], mp[8600200], 7036010, 7036000]
e['effect'] = dict(type='native', variants=[dict(label='', sp=sp)])
V20_ROWS['NF-hit-hp'] = 6 * 4
# the game's 命中回精力 7100100 / 7100110 (V+),
# 周围我方 +4/s 7050000 (allies only), and the same +4 for oneself: a copy of the permanent 8020200 (+4, as the talisman / affix)
_st = take(1); clone(8020200, _st, '[Relic] 自身精力恢复速度 +4', {})
LINE['NF-hit-stamina']['effect'] = dict(type='native', variants=[dict(label='', sp={g: [7100100 if g < 5 else 7100110, 7050000, _st] for g in range(1, 7)})])
per_grade('NF-7012300', [7012300], [7012300], lambda i, f, v, g: {k: round(1 - v / 100, 6) for k in CUT8}, vals=[24] * 6)
# this line is the pool's 低血减伤 again, : 20 % per copy, multiplied, Core's
# kLowHpDrRow + k counted together with NF-7012200's copies. Its 24 % rows above stay (no row moves) but are no longer put on.
assert LINE['NF-7012300']['values'] == [20] * 6, LINE['NF-7012300']['values']
for _rows in LINE['NF-7012300']['effect']['variants'][0]['sp'].values(): _rows.clear()
per_grade('NF-knockback-defense', [7240000, 7240001, 7240013], [7240000],
          lambda i, f, v, g: dict({k: round(1 - v / 100, 6) for k in CUT8}, toughnessDamageCutRate=round(1 - v / 100, 6)) if i == 7240013 else {})
per_grade('NF-6090000', [7090000, 7090001, 7090002], [7090000],    # 7090002 (1.65 of 5) scaled the same way
          lambda i, f, v, g: {'ultimateArtGauge': round(f['ultimateArtGauge'] * v / 5, 3)} if i in (7090001, 7090002) else {})
per_grade('NF-economy', [7110000], [7110000], lambda i, f, v, g: {'soulRate': round(1 + v / 100, 6)}, also=[7230000])

# heals that reach allies through a bullet: per grade the behaviour (BehaviorParam_PC) and the bullet (no sfx: safe to copy)
# are copied too, ids BULLET_BASE + 10.. (Bullet and BehaviorParam_PC 89797000-099 reserved)
V20_BULLETS = []
def ally_bullet(tag, beh_src, bul_src, pay_src, pay_copy, more=None):
    n = len(V20_BULLETS); bu = BULLET_BASE + 10 + n; bh = BEH_BASE + 10 + n
    raw_clone('Bullet', bul_src, bu, f'[Relic] {tag}', {'spEffectId0': pay_src, 'sfxId_Bullet': -1}, dict({'spEffectId0': pay_copy}, **(more or {})))
    raw_clone('BehaviorParam_PC', beh_src, bh, f'[Relic] {tag}', {'refType': 1, 'refId': bul_src}, {'refId': bu})
    V20_BULLETS.append((bu, bh))
per_grade('NF-7012200', [7012200, 7012201, 7012202], [7012200],
          lambda i, f, v, g: {'changeHpRate': -v} if i == 7012201 else {'behaviorId': BEH_BASE + 10 + len(V20_BULLETS)} if i == 7012202 else {},
          extra=lambda g, v, m: ally_bullet(f'血量偏低回血 {v:g}%', 990902000, 900902000, 7012201, m[7012201]))
# 持续恢复血量 also puts on this low-HP regen (the same rows, per grade after its own); NF-7012200
# itself (out of the pool) keeps them for relics that have it
assert LINE['NF-passive-hp']['allValues']['血量偏低时每秒恢复血量上限 %'] == LINE['NF-7012200']['values']
for _g, _rows in LINE['NF-7012200']['effect']['variants'][0]['sp'].items(): LINE['NF-passive-hp']['effect']['variants'][0]['sp'][_g].extend(_rows)
per_grade('NF-kill-heal-team', [7090100, 7090101, 7090102, 8630000, 8630001], [7090100, 8630000],
          lambda i, f, v, g: {'changeHpRate': -v} if i in (7090102, 8630001) else {'behaviorId': BEH_BASE + 10 + len(V20_BULLETS)} if i == 7090101 else {},
          extra=lambda g, v, m: ally_bullet(f'打倒敌人回血 {v:g}%', 990901000, 900901000, 7090102, m[7090102]))
assert len(V20_BULLETS) == 12

# 周围陷入异常状态时，持续恢复血量: per grade one payload (15 + v% per 1.3 s, 15 s) and the six listeners (rot + the previous five)
e = LINE['NF-7260900']; sp = {}
for g in range(1, 7):
    v = e['values'][g - 1]; pay = take(1); lis = take(1 + len(VICINITY))
    clone(7260901, pay, f'[Relic] 周围异常时回血 {GN[g - 1]} {v:g}%', {'changeHpRate': -v})
    clone(7260900, lis, f'[Relic] 周围腐败时回血 {GN[g - 1]}', {'cycleOccurrenceSpEffectId': pay})
    for k, (si, label) in enumerate(VICINITY):
        clone(7260900, lis + 1 + k, f'[Relic] 周围{label}时回血 {GN[g - 1]}', {'invocationConditionsStateChange1': si, 'cycleOccurrenceSpEffectId': pay})
    sp[g] = [lis + k for k in range(1 + len(VICINITY))]
e['effect'] = dict(type='native', variants=[dict(label='', sp=sp)])
V20_ROWS['NF-7260900'] = 6 * (2 + len(VICINITY))
# 低血时减伤 joins 低血时群体回血 at a fixed 24 % (NF-7012300's own grade-VI row, the game's 7012300 at
# conditionHp 40; NF-7012300 itself is out of the pool), and 蓄力法术后减伤 35 -> 20 % (the game's 7037100 -> 7037101 copied
# once: every 0.65 rate of 7037101, damage and ailment build-up, becomes 0.8)
# the 减伤 left these lists; its own rows, one per copy, multiplied (build_catalog block). Nothing is
# allocated here, so no row moves.
assert set(LINE['NF-7012200']['allValues']['减伤 %']) == {20}
_cv = LINE['NF-charged-spell-guard']['values']; assert len(set(_cv)) == 1
_cs = clone_chain([7037100, 7037101], f'{_cv[0]:g}%', lambda i, f: {k: round(1 - _cv[0] / 100, 6) for k, x in f.items()
                  if isinstance(x, float) and abs(x - 0.65) < 1e-6} if i == 7037101 else {})
LINE['NF-charged-spell-guard']['effect'] = dict(type='native', variants=[dict(label='', sp={g: [_cs[7037100]] for g in range(1, 7)})])
# 圣杯瓶援护 without the game's 7010200 - that one swaps the flask row for 7010220 (own
# heal 60 -> 50 %, and no state 625, so 圣杯瓶随机增益 would not fire either). One value at every grade; 苔药等 fixed at the
# game's +1 row 7030210 (80). Ally heal = the game's ally gradual heal 7010241 (1 % pulses 8978471) stretched: 45 in 6 s.
# Core puts the spawns on (buffs::Flask,
# RelicBuffs.inc) on every drink - the 625 marker of 圣杯瓶随机增益 (armed for either line), or 7010230 showing up: with the in-run

#   plain drink -> allies 45 % in 6 s; slow drink -> 60 % in 8 s (same 7.5 %/s, the slow flask's 8 s) + 全属性 +2 for 20 s (the
#   slow flask's own per-drink +2, 8978400); with 圣杯瓶随机增益 allies also get the kind and grade one rolled (FLASK_VALS).
# Bullets: copies of 900102241 (life 0.1, allies only) at 30 m.
AID_RADIUS = 30.0
_aid = take(5); AID_PAY, AID_SPAWN, AID_PAY_SLOW, AID_ATTR, AID_SPAWN_SLOW = range(_aid, _aid + 5)
clone(7010241, AID_PAY, '[Relic] 圣杯瓶援护 我方 6 秒 45%', {'effectEndurance': 6.0, 'motionInterval': round(6 / 45, 6)})

# only this machine spawned the bullet, and its hits on the teammates' copies were refused (a synced payload on a remote
# copy); synced, each teammate's machine spawns it from this player's copy and heals its own player (memory speffect-net-sync).
ally_bullet('圣杯瓶援护 我方 6 秒 45%', 900102241, 900102241, 7010241, AID_PAY, {'hitRadius': AID_RADIUS})
clone(7010282, AID_SPAWN, '[Relic] 圣杯瓶援护 放 bullet', {'behaviorId': V20_BULLETS[-1][1], 'isDisableNetSync': 0})
clone(7010241, AID_PAY_SLOW, '[Relic] 圣杯瓶援护 缓慢恢复 我方 8 秒 60%', {'effectEndurance': 8.0, 'motionInterval': round(8 / 60, 6)})
clone(8978400, AID_ATTR, '[Relic] 圣杯瓶援护 缓慢恢复 我方 全属性 +2 20 秒', dict(ALLY_TARGET, iconId=20406, spEffectTextId_1=8978464))
ally_bullet('圣杯瓶援护 缓慢恢复 我方 8 秒 60%', 900102241, 900102241, 7010241, AID_PAY_SLOW, {'spEffectId1': AID_ATTR, 'hitRadius': AID_RADIUS})
clone(7010282, AID_SPAWN_SLOW, '[Relic] 圣杯瓶援护 缓慢恢复 放 bullet', {'behaviorId': V20_BULLETS[-1][1], 'isDisableNetSync': 0})
AID_BUFF_PAY = take(36); AID_BUFF_SPAWN = take(36)
for _g in range(6):
    for _k in range(6):
        _i = _g * 6 + _k
        _src, _dst, _name, _over = flask_row(_g, _k, AID_BUFF_PAY + _i, ally=True)
        clone(_src, _dst, _name, _over)
        ally_bullet(_name[8:], 900102241, 900102241, 7010241, _dst, {'hitRadius': AID_RADIUS})
        clone(7010282, AID_BUFF_SPAWN + _i, f'[Relic] 圣杯瓶援护 随机增益 放 bullet {_g + 1}-{_k}',
              {'behaviorId': V20_BULLETS[-1][1], 'isDisableNetSync': 0})
assert len(V20_BULLETS) <= 90, len(V20_BULLETS)   # Bullet / BehaviorParam_PC 89797000-099
LINE['NF-item-support']['effect'] = dict(type='native', variants=[dict(label='', sp={g: [7030210] for g in range(1, 7)})])
HOLES_LEFT = sum(r[1] for r in HOLE_RUNS)
