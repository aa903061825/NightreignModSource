# exec'd by build_catalog.py after the lines are built (same namespace: alloc, clone, rows, fields, cat_lines, next_id).
# Rows for mechanisms added on . Every allocation here comes after the original catalog, so older ids do not move.
#   hks      : HKS-read lines, one marker per copy count k (k relics carrying it) -> payload k (rate^k, 减伤 0.8^k)
#   trigger  : a native trigger row Core keeps on the player; when its sentinel shows up Core takes the trigger off for
#              the cooldown (10 s 绝招命中回血 / 3 s 出血连锁), so multi-hit attacks and bleed chains cannot loop
import math
BULLET_BASE = 89797000   # Bullet + BehaviorParam_PC, reserved with ids/id-request-2.json
BEH_BASE = 89797000
LINE = {e['id']: e for e in cat_lines}
HKS = {}
TRIG = {}

def raw_clone(param, src, dst, name, pins, over):
    rows.append(dict(type='cloneMatchingRow', targetParam=param, sourceParam=param, sourceRowId=src, sourceFieldMatches=pins,
                     targetRowId=dst, targetRowName=name, insertion='after-target-id-group', fieldOverrides=over))

# ---------------------------------------------------------------- HKS lines (c0000.hks RelicHksUpdate)
def hks_rows(fid, label, payload_src, payload_over, first=None):
    marks, pays = [], []
    fixed = iter(HKS_FIXED[fid])   # pinned ids (build_catalog.py), HKS has them as literals
    for k in range(1, 7):
        if k == 1 and first:
            marks.append(first[0]); pays.append(first[1]); continue
        m, p = next(fixed)
        clone(9778500, m, f'[Relic] HKS marker {label} x{k}', {'isDisableNetSync': 0})
        clone(payload_src, p, f'[Relic] {label} x{k}', payload_over(k))
        marks.append(m); pays.append(p)
    LINE[fid]['effect'].update(markers=marks, payloads=pays)
    HKS[fid] = dict(markers=marks, payloads=pays)

ULT_OVER = lambda k: dict(conditionHp=-1, stateInfo=0, vfxId=-1, spCategory=20, spEffectTextId_1=-1, iconId=20010,
                          **{a: round(1.18 ** k, 6) for a in ATK})
# k = 1 is M0's pair (89779904 / 89779912, in the M0 config build_reg.py adds)
hks_rows('NF-ultimate-full-attack', '绝招量表满时攻击力', 8660000, ULT_OVER, first=(89779904, 89779912))
CUT8 = PHYS_CUT + ELEM_CUT
# payload spCategory 20 (7006200 is 10): HKS RelicMarked adds the payload while it does not see it, and a 10 row gets a new
# node per add (A1) - 20 refreshes the same id in place, as the ult-gauge payloads (ULT_OVER)
hks_rows('NF-skill-cooldown-defense', '技艺冷却期间减伤率', 7006200, lambda k: dict({f: round(0.8 ** k, 6) for f in CUT8}, spCategory=20))

# ---------------------------------------------------------------- 绝招命中敌人时，恢复血量
# trigger = the native on-hit row (stateInfo 2103, like 8600100) filtered to ult attacks (AtkParam subCategory 123,
# as the Executor's 7034402 filters 122); the heal (on the attacker, one tick like 8600105) is the sentinel.
L = LINE['NF-ultimate-hit-heal']; vals = L['values']; trig = {}
for g in L['grades']:
    v = vals[g - 1]; p = alloc(1); h = alloc(1)
    clone(8600100, p, f'[Relic] 绝招命中时恢复血量 {v}% trigger', dict(atkOccurrenceSpEffectId=h, magicSubCategoryChange1=123, isDisableNetSync=1))
    clone(8600105, h, f'[Relic] 绝招命中时恢复血量 {v}%', dict(changeHpPoint=0, changeHpRate=-float(v), effectEndurance=0.5, motionInterval=1.0, isDisableNetSync=1))
    trig[g] = (p, h, 10000)
L['effect'].update(trig=trig); TRIG[L['id']] = trig

# ---------------------------------------------------------------- 周围陷入出血时，使周围的敌人累积出血
# trigger = the native 周围出血 cycle row (8981902: state 379 -> cycleOccurrence) -> X: spawn behaviour at the player's
# dummy 900 (stateInfo 275, like 186 / 1630) -> Bullet = the game's own blood-loss vicinity bullet 1600 (no sfx, opposing
# team only, zero-damage AtkParam 2) carrying our buildup row (a copy of Reduvia's bullet bleed 870) instead of 8920301.
L = LINE['NF-bleed-chain']; bl = L['allValues']['出血累积']; rad = L['allValues']['半径 m']; trig = {}
for i, g in enumerate(L['grades']):
    v, r = bl[g - 1], rad[g - 1]
    p = alloc(1); x = alloc(1); s = alloc(1); bu = BULLET_BASE + i; bh = BEH_BASE + i
    clone(870, s, f'[Relic] 出血连锁 出血累积 {v}', dict(bloodAttackPower=int(v)))
    raw_clone('Bullet', 1600, bu, f'[Relic] 出血连锁 {v} r{r}', {'atkId_Bullet': 2, 'spEffectId0': 8920301, 'sfxId_Bullet': -1},
              {'spEffectId0': s, 'hitRadius': float(r), 'hitRadiusMax': float(r)})
    raw_clone('BehaviorParam_PC', 8100, bh, f'[Relic] 出血连锁 {v}', {'refType': 1, 'refId': 1600}, {'refId': bu})
    clone(186, x, f'[Relic] 出血连锁 {v} spawn', dict(behaviorId=bh, effectEndurance=0.5, motionInterval=1.0, isDisableNetSync=1))
    clone(8981902, p, f'[Relic] 出血连锁 {v} trigger', dict(cycleOccurrenceSpEffectId=x, isDisableNetSync=1))
    trig[g] = (p, x, 3000)
L['effect'].update(trig=trig); TRIG[L['id']] = trig

# ---------------------------------------------------------------- 核心遗物 engines: one row per combined multiplier
# Core multiplies every engine source of a kind (初始日, 等级上限, 猎首 stacks, per level / per exchange, the engine's
# own) into one number and keeps the matching row on (1 % steps), so stacking never depends on native categories.
ENGINE = {}
def eng_rows(key, label, src, fields_, lo, hi, extra=None):
    base = next_id[0]; n = hi - lo + 1
    for i in range(n):
        m = (lo + i) / 100
        over = {f: round(m, 6) for f in fields_}
        if extra: over.update(extra)
        clone(src, alloc(1), f'[Relic] 核心遗物 {label} x{m:.2f}', over)
    ENGINE[key] = dict(base=base, lo=lo, hi=hi)
eng_rows('atk', '攻击力', 7001400, ATK, 80, 300)
eng_rows('cut', '受到的伤害', 7006200, PHYS_CUT + ELEM_CUT, 50, 150)
eng_rows('hp', '血量上限', 7610400, ['maxHpRate'], 100, 300)
eng_rows('soul', '获得的卢恩', 6840000, ['soulRate'], 20, 250)
# orbs: 27 colour tuples x 3 ItemLotParam_enemy rows (one ItemTable each: 4200100 blue / 4200200 purple / 4200600 gold, weight
# 1000), cloned from 大器晚成's 89762340 (first choice fixed purple). Core picks the tuple for the colours it rolled.
ORB_BASE = 89797100
ORB_TABLE = [4200100, 4200200, 4200600]
for t in range(27):
    cs = (t // 9, t // 3 % 3, t % 3)
    for k in range(3):
        raw_clone('ItemLotParam_enemy', 89762340, ORB_BASE + t * 10 + k, f'[Relic] 核心遗物 潜在能力 {"蓝紫金"[cs[0]]}{"蓝紫金"[cs[1]]}{"蓝紫金"[cs[2]]} {k + 1}',
                  {'lotItemId01': 4200200, 'lotItemCategory01': 7, 'lotItemBasePoint01': 1000}, {'lotItemId01': ORB_TABLE[cs[k]]})
ENGINE['orb'] = dict(base=ORB_BASE)

# ---------------------------------------------------------------- 据点: the exact layer rows Core keeps on

# with spCategory 0, so the game's 204 "existing + 1" step never touches them; Core swaps the row when the count moves.
OUTPOST = []
base = next_id[0]
for n in range(1, 31): clone(7001400, alloc(1), f'[Relic] 据点 攻击力 {n}层', {f: round(1 + 0.015 * n, 6) for f in ATK})
OUTPOST.append((base, 30))
for label, src in (('血量上限与减伤率', 7060301), ('感应与异常抗性', 7060501), ('精力上限与强韧度', 7060601)):
    base = next_id[0]
    for n in range(10): clone(src + n, alloc(1), f'[Relic] 据点 {label} {n + 1}层', {'spCategory': 0, 'categoryPriority': 0})
    OUTPOST.append((base, 10))

# 苦行 has no cap (round two), so the attack / HP rows go on to x5.00 -- allocated last so no id above moves
eng_rows('atk2', '攻击力', 7001400, ATK, 301, 500)
eng_rows('hp2', '血量上限', 7610400, ['maxHpRate'], 301, 500)

(OUT / 'hks_ids.json').write_text(json.dumps(HKS, ensure_ascii=False, indent=1), encoding='utf-8')
