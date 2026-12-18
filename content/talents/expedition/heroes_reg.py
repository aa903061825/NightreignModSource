# 由 data/start-rows.json 与 data/weapon-copies.json 生成天赋、转职和初始装备改动。
# - SpEffectParam：潜在能力 1262210+k（遗物 7630000+100k 的副本，树）；各英雄转职 1262400+10h+k（自己的两条 = 属性遗物
#    764hX00 原样复制；新的两条 = 764h000 的副本，heroStatusModifier 指向新行）。


#  - CharaInitParam 50700 回原版（玛莲妮亚的初始化行；面板按等级取 HeroStatusParam，这行属性不起作用，照表改回）。
# - EquipParamWeapon：出击武器副本（初始武器 = 英雄武器标记 isHeroPointCorrect 1；额外 = 不带），originEquipWep* 指向自己（做法）。
# 输出 reg/heroes-on-t4.json。
# usage: py -3.11 -I scripts/heroes_reg.py
import hashlib
import json
from pathlib import Path

W = Path(__file__).resolve().parent.parent
base = W / 'reg' / 't4' / 'regulation.bin'
D = W / 'data'
S = json.loads((D / 'start-rows.json').read_text(encoding='utf-8'))
COPIES = json.loads((D / 'weapon-copies.json').read_text(encoding='utf-8'))
STATS = ['statVigor', 'statMind', 'statEndurance', 'statStrength', 'statDexterity', 'statIntelligence', 'statFaith', 'statArcane']


def rows(name):
    return {r['id']: {c['internalName']: c['value'] for c in r['cells']}
            for r in json.loads((D / 'inv' / name).read_text(encoding='utf-8-sig'))['rows']}


HSP = rows('hero-status.json')
SP_IDS = {r['id'] for r in json.loads((D / 'inv' / 'sp-all.json').read_text(encoding='utf-8-sig'))['rows']}
WEP = rows('wep-all.json')
ops, definitions = [], {}


def clone(param, src, pins, tid, over, name=None, dup=False):
    op = {'type': 'cloneMatchingRow', 'targetParam': param, 'sourceParam': param, 'sourceRowId': src, 'sourceFieldMatches': pins,
          'targetRowId': tid, 'insertion': 'after-target-id-group', 'fieldOverrides': over}
    if name:
        op['targetRowName'] = name
    if dup:
        op['allowDuplicateTargetId'] = True
    ops.append(op)


def edit(param, rid, pins, over, name=None):   # same id, changed fields, then the old row goes
    clone(param, rid, pins, rid, over, name=name, dup=True)
    ops.append({'type': 'removeRow', 'targetParam': param, 'rowId': rid, 'occurrence': 0, 'expectedFields': pins})


def want(t, i, purpose):
    # Keep an index of the rows this recipe defines.
    definitions[t, i] = purpose


# as poisonInflictRate and multiplies into every hit (no -1 skip), so poison builds negative while one is on (玛莲妮亚的意志
# 707095/707097/707098 + 7172120..23, 精准格挡回血 707072/707073, Kengeki 2002xx, …); 37 also have NaN curseInflictRate.
# List: scripts/tree/inflict_fix_rows.py -> data/inflict-fix-rows.json. Clones read the input row, so copies of these set it too.
for rid, fx in json.loads((D / 'inflict-fix-rows.json').read_text(encoding='utf-8')).items():
    edit('SpEffectParam', int(rid), {'poisonInflictRate': -1}, fx['set'])

# ---------------------------------------------------------------- SpEffectParam
for r in S['rows']:
    if r['node'] == 'latent' or (r['node'] == 'class' and 'hero' in r):
        assert r['id'] not in SP_IDS, r
        over = dict(r.get('set') or {})
        clone('SpEffectParam', r['relic'], {'stateInfo': 2122 if r['node'] == 'latent' else 2123}, r['id'], over,
              name=f'夜咒 {"潜在能力" if r["node"] == "latent" else "转职"}「{r["name"]}」' + (f'（英雄 {r["hero"]}）' if 'hero' in r else ''))
        want('SpEffectParam', r['id'], f'天赋树 出击「{r["name"]}」（{r["relic"]} 副本）')
    elif r['node'] == 'sorc' and 'hero' in r:   # 隐士's 魔法: the relic's 2128 row as it is (as 送葬者's 祷告 rows)
        assert r['id'] not in SP_IDS, r
        # 卡利亚迅剑 has no relic: 魔法辉剑's 7360600 (startMagicId 4390 = r['from']) with its own spell (r['magic'])
        pin, over = ({'stateInfo': 2128, 'startMagicId': r['from']}, {'startMagicId': r['magic']}) if 'magic' in r else ({'stateInfo': 2128}, {})
        clone('SpEffectParam', r['relic'], pin, r['id'], over, name=f'夜咒 魔法「{r["name"]}」（英雄 {r["hero"]}）')
        want('SpEffectParam', r['id'], f'天赋树 出击 魔法「{r["name"]}」（{r["relic"]} 副本）')
    elif r['node'] == 'inc' and 'magic' in r:   # 燃火 has no relic: 火焰啊！'s 7370600 (startMagicId 6001 = r['from']) with 6000
        assert r['id'] not in SP_IDS, r
        clone('SpEffectParam', r['relic'], {'stateInfo': 2128, 'startMagicId': r['from']}, r['id'], {'startMagicId': r['magic']},
              name=f'夜咒 出击祷告换成「{r["name"]}」（遗物 {r["relic"]} 副本）')
        want('SpEffectParam', r['id'], f'天赋树 出击 祷告「{r["name"]}」（{r["relic"]} 副本）')
    elif 'goods' in r:   # 壶／大壶 with no 出击 relic: 火焰壶's relic row with this pot and amount (tree_ut POT_RELIC)
        assert r['id'] not in SP_IDS, r
        # + the ERR greases, cloned from 火油脂's relic 7122200 (its startGoodsId 1400 = r['from'])
        clone('SpEffectParam', r['relic'], {'stateInfo': 2102, 'startGoodsId': r.get('from', 300), 'startingItemAmount': 2}, r['id'],
              {'startGoodsId': r['goods'], 'startingItemAmount': r['amount']},
              name=f'夜咒 出击携带「{r["name"]}」×{r["count"]}（遗物 {r["relic"]} 副本，数量 {r["amount"]}）')
        want('SpEffectParam', r['id'], f'天赋树 出击携带「{r["name"]}」×{r["count"]}（{r["relic"]} 副本）')
    else:
        assert r['id'] in SP_IDS, r   # 送葬者's and the shared rows: already in t4

# endless). 1262500..1262503 = the 技艺／绝招／能力 picks and 妖刀闪避: synced (the stance is drawn from them on every machine);
# 1262504.. = the relic nodes: local (HKS on the owner's machine routes them; the effects it puts on sync themselves).
EXEC_MARKS = {1262500: '技艺「强化防御」', 1262501: '绝招「水鸟回旋」', 1262502: '能力「玛莲妮亚的意志」',   # 妖刀闪避 1262503 dropped (unused)
              1262504: '鬼气', 1262505: '解放回血', 1262506: '咆哮回血', 1262507: '兽之怒', 1262508: '不屈回生', 1262509: '不屈强化',
              1262510: '反击回量', 1262511: '追加反击', 1262512: '三度见切', 1262513: '冷却重置', 1262514: '随机附魔',
              1262515: '幻影追斩', 1262516: '精准格挡回血', 1262517: '水鸟之舞',
              1262573: '日兽', 1262574: '影兽', 1262576: '残影'}   # 日兽／影兽 pick the beast form = synced
EXEC_MARKS.update({1262594: '只化日兽', 1262595: '只化影兽'})   # 1262573／1262574 now = 日兽强化／影兽强化 (names kept: reserved)
EXEC_SYNCED = {1262573, 1262574, 1262594, 1262595}   # the form (locks) and the beast's private clips (强化) on every machine
EXEC_ROWS = {1262575}   # 弹反蓄能: a state row (stateInfo 65005) its private gauge rows need
assert set(EXEC_MARKS) | EXEC_ROWS == {-a for h, _, a in S['nodeFx'] if a < 0 and h == 7} | {1262500, 1262501, 1262502}, 'markers vs trees.py'
for i, nm in EXEC_MARKS.items():
    assert i not in SP_IDS, i
    clone('SpEffectParam', 9778500, {'stateInfo': 0, 'isDisableNetSync': 0}, i,
          {} if i <= 1262502 or i in EXEC_SYNCED else {'isDisableNetSync': 1},
          name=f'夜咒 执行者树 {nm}')
    want('SpEffectParam', i, f'天赋树 执行者 {nm}（9778500 副本）')

# Node markers: copies of 9778500 like the 执行者 nodes, local (the owner's c0000.hks reads them).
# 轻步 1262524 dropped (a00 27240～27243 are the 送葬者's trance step, not the 女爵's); the id stays unused.
NODE_MARKS = {1262518: (0, '追踪者树 飞索'), 1262519: (2, '铁之眼树 毒矢'), 1262520: (0, '追踪者树 绝境桩击'),
              1262522: (3, '女爵树 长幕'), 1262523: (3, '女爵树 连演'),
              1262528: (1, '守护者树 暴风'), 1262529: (1, '守护者树 钢铁步伐'), 1262531: (1, '守护者树 风之领域'),
              1262532: (1, '守护者树 万兵防反'), 1262533: (1, '守护者树 双戟'), 1262534: (1, '守护者树 迅戟'),
              1262553: (1, '守护者树 烈风'), 1262554: (1, '守护者树 回风'), 1262726: (1, '守护者树 孤注'),   # 孤注

              1262566: (4, '无赖树 碎岩'), 1262567: (4, '无赖树 乘势'), 1262568: (4, '无赖树 碑顶'),
              1262569: (5, '复仇者树 号令'), 1262570: (5, '复仇者树 留守'), 1262604: (5, '复仇者树 家人齐聚'),   # 家人齐聚
              1262572: (8, '学者树 圣杯投掷'),
              1262582: (4, '无赖树 碑震'),
              1262606: (9, '送葬者树 无尽葬仪'),

              1262609: (1, '守护者树 推风'), 1262610: (1, '守护者树 风爆'), 1262611: (1, '守护者树 圣风'), 1262612: (1, '守护者树 翼风'),
              1262615: (1, '守护者树 承击'),   # 不灭之翼 1262614 dropped (unused); 展翼救援 1262613 too
              1262678: (1, '守护者树 长风'),   # the node is a marker now; c0000.hks puts 长风's root copy 1262679 on
              1262616: (1, '守护者树 回春之风'), 1262617: (1, '守护者树 庇护'), 1262618: (1, '守护者树 挑衅'), 1262619: (1, '守护者树 升风')}   # 终末葬仪's kill refill (c0000.hks NCUTUltStart / NCUTUltRefillTick)
# 守护者: 暴风／钢铁步伐／迅戟 pick which clips play (FiaGuardianCoreRoute, FiaHalberd*Route), so every machine needs them: synced.
MARK_OVER = {1262528: {}, 1262529: {}, 1262534: {},
             1262566: {}, 1262567: {}, 1262572: {}}   # 碎岩 picks the stomp clip, 乘势 the follow-ups', 圣杯投掷 the air throw
# 守护者 重落: a real effect row (ult damage), not a marker. 隐士 元素护盾 1262571: a state row (stateInfo 65004) the shield
# rows need (invocationConditionsStateChange1), so every way a shield is given follows the node
NODE_ROWS = {1262571, 1262583, 1262596}   # 重落 1262530 left the tree; its row stays (reserved, unused). 狂怒 root (an effect row), 吸收回复 state row (stateInfo 65006)

# adds to it: plain category (20 would let one replace the other), not saved (as the other tree rows)
COUNT_COPIES = {1262607: (7033200, '追踪者树 钩爪储备'), 1262608: (7270100, '铁之眼树 匕首储备')}
for i, (src, nm) in COUNT_COPIES.items():
    assert i not in SP_IDS, i
    clone('SpEffectParam', src, {'additionalCharacterSkillUse': 1, 'spCategory': 20}, i, {'spCategory': 0, 'saveCategory': -1},
          name=f'夜咒 {nm}（技艺使用次数 +1）')
    want('SpEffectParam', i, f'天赋树 {nm} 技艺使用次数+1（{src} 副本）')
NODE_ROWS |= set(COUNT_COPIES)
assert set(NODE_MARKS) | NODE_ROWS == {-a for h, _, a in S['nodeFx'] if a < 0 and h != 7 and -a not in SP_IDS}, 'markers vs trees.py'
for i, (h, nm) in NODE_MARKS.items():
    assert i not in SP_IDS, i
    clone('SpEffectParam', 9778500, {'stateInfo': 0, 'isDisableNetSync': 0}, i, MARK_OVER.get(i, {'isDisableNetSync': 1}), name=f'夜咒 {nm}')
    want('SpEffectParam', i, f'天赋树 {nm}（9778500 副本）')
# one-shot bullet emitters (the 99832001 way: stateInfo 275 + behaviorId + dmypoly; the owner's c0000.hks puts them on)
def emitter(i, bullet, what):
    clone('SpEffectParam', 99832001, {'stateInfo': 275, 'behaviorId': 99832000}, i, {'behaviorId': i, 'dmypolyId': 900},
          name=f'夜咒 {what} 发射')
    want('SpEffectParam', i, f'天赋树 {what} 发射（99832001 副本）')
    clone('BehaviorParam_PC', 99832000, {'refType': 1, 'refId': 99832000}, i, {'refId': bullet}, name=f'夜咒 {what}')
    want('BehaviorParam_PC', i, f'天赋树 {what}（99832000 副本，子弹 {bullet}）')
# 追踪者 绝境桩击: 第六感 -> the charged 袭击桩 (30900000 -> blast 30900001, 4.5 m), HKS WylderAutoStakeUpdate
emitter(1262521, 30900000, '追踪者树 绝境桩击')
# a SpEffect-fired bullet gets no weapon AR, and the
# charged blast 700000001 is all weapon correction (150 %, poise 3000 %), so 1262521 hit for 0 (1262521 is no longer fired). Now
# one fixed-value copy per hero level (markers 221-235 = common.emevd 1900998493; HKS WylderAutoStakeLevel): ult weapon 60010000 =
# 205 phys + 205 fire, no stat scaling, reinforce 8000 + (level - 1) = x(1 + 0.07 (level - 1)); blast = AR x 150 %, poise
# 5 x 3000 % = 150, stamina 30 x 900 % = 270. 地火 = relic 7010500 (stateInfo 2016) on the ult: 30900101 (ring of 12 falling bullets)
# -> 30900102 fire patches (10 s, 26 % of the fire AR a tick); HKS fires the level's ring with the blast when the relic is on.
STAKE_LV, STAKE_FIRE_LV, STAKE_PATCH_LV = 1262767, 1262782, 1262797   # + level - 1
STAKE_ZERO = {k: 0 for k in ('atkPhysCorrection', 'atkMagCorrection', 'atkFireCorrection', 'atkThunCorrection', 'atkDarkCorrection',
                             'atkStamCorrection', 'atkSuperArmorCorrection')}
STAKE_BLAST = [round(205 * (1 + 0.07 * (lv - 1)) * 1.5) for lv in range(1, 16)]
STAKE_TICK = [round(205 * (1 + 0.07 * (lv - 1)) * 0.26) for lv in range(1, 16)]
assert STAKE_BLAST == [308, 329, 351, 372, 394, 415, 437, 458, 480, 501, 523, 544, 566, 587, 609], STAKE_BLAST
assert STAKE_TICK == [53, 57, 61, 64, 68, 72, 76, 79, 83, 87, 91, 94, 98, 102, 106], STAKE_TICK
for lv in range(1, 16):
    i, j, k = STAKE_LV + lv - 1, STAKE_FIRE_LV + lv - 1, STAKE_PATCH_LV + lv - 1
    blast, tick = STAKE_BLAST[lv - 1], STAKE_TICK[lv - 1]
    clone('AtkParam_Pc', 700000001, {'atkPhysCorrection': 150, 'atkSuperArmorCorrection': 3000}, i,
          dict(STAKE_ZERO, atkPhys=blast, atkFire=blast, atkStam=270, atkSuperArmor=150),
          name=f'夜咒 追踪者树 死线轰击 Lv{lv} 爆炸（700000001 副本，固定 {blast}＋火 {blast}）')
    want('AtkParam_Pc', i, f'天赋树 追踪者 死线轰击 Lv{lv} 爆炸攻击（700000001 副本）')
    clone('Bullet', 30900001, {'atkId_Bullet': 700000001}, i, {'atkId_Bullet': i},
          name=f'夜咒 追踪者树 死线轰击 Lv{lv} 爆炸（30900001 副本）')
    want('Bullet', i, f'天赋树 追踪者 死线轰击 Lv{lv} 爆炸（30900001 副本）')
    emitter(i, i, f'追踪者树 死线轰击 Lv{lv}')
    clone('AtkParam_Pc', 700000030, {'atkFireCorrection': 26, 'isAddBaseAtk': 1}, j, dict(STAKE_ZERO, isAddBaseAtk=0, atkFire=tick),
          name=f'夜咒 追踪者树 死线轰击 Lv{lv} 地火（700000030 副本，火 {tick}／下）')
    want('AtkParam_Pc', j, f'天赋树 追踪者 死线轰击 Lv{lv} 地火攻击（700000030 副本）')
    clone('Bullet', 30900102, {'atkId_Bullet': 700000030}, k, {'atkId_Bullet': j},
          name=f'夜咒 追踪者树 死线轰击 Lv{lv} 地火（30900102 副本）')
    want('Bullet', k, f'天赋树 追踪者 死线轰击 Lv{lv} 地火（30900102 副本）')
    clone('Bullet', 30900101, {'HitBulletID': 30900102}, j, {'HitBulletID': k},
          name=f'夜咒 追踪者树 死线轰击 Lv{lv} 地火落点（30900101 副本）')
    want('Bullet', j, f'天赋树 追踪者 死线轰击 Lv{lv} 地火落点（30900101 副本）')
    emitter(j, j, f'追踪者树 死线轰击 Lv{lv} 地火')
# 女爵 长幕: her Finale (30903010 / 30903011, 30 m) also fires 1262525 = a copy without look, sound or shooter pulse that marks
# everyone it reaches with 1262526 (25 s; c0000.hks FiaV1Tick: 专注值 regen 70901 while on, 隐身 703500 runs on as 1262527)
emitter(1262525, 1262525, '女爵树 长幕')
clone('Bullet', 30903010, {'spEffectId0': 703500, 'spEffectIDForShooter': 70905}, 1262525,
      {'sfxId_Bullet': -1, 'spEffectIDForShooter': -1, 'spEffectId0': 1262526, 'spEffectId1': -1}, name='夜咒 女爵树 长幕（终幕范围）')
want('Bullet', 1262525, '天赋树 女爵 长幕 范围（30903010 副本）')
clone('SpEffectParam', 9778500, {'stateInfo': 0}, 1262526, {'effectEndurance': 25, 'effectTargetEnemy': 0}, name='夜咒 女爵树 长幕 受者')
want('SpEffectParam', 1262526, '天赋树 女爵 长幕 受者（9778500 副本）')
clone('SpEffectParam', 703500, {'stateInfo': 600, 'effectEndurance': 25}, 1262527, {'effectEndurance': 10}, name='夜咒 女爵树 长幕 隐身续')
want('SpEffectParam', 1262527, '天赋树 女爵 长幕 隐身续（703500 副本）')

# 暴风 1262528: c0000.hks routes the whirlwind to the private a686 clips only with it; guardian_tae.py points their judges
# 6050／6055／6084／6086 at 6930..6933 = copies of the package's chains (the shared rows go back to vanilla below).
# Copies first (cloneMatchingRow reads the row as it is when the op runs), then the in-place edits.
G_ATK = {1262540: (600000050, 280, '暴风 蓄力旋风'), 1262541: (600000055, 135, '暴风 旋风')}
COR = ('atkPhysCorrection', 'atkMagCorrection', 'atkFireCorrection', 'atkThunCorrection', 'atkDarkCorrection')
# project tag 246 = guardian charged whirlwind (subCategory2; unused by any row before), the only
# thing 烈风's standing 1262560 matches: 600000050 (charged; 推风's tornadoes ride 600000050／1262540), 暴风's 1262540, 圣风's
# 1262719／1262723. Uncharged rows and 风爆 stay untagged.
GALE_TAG = {'subCategory2': 246}
# a bullet hit is matched against the
# tags of the blank bullets above it, not only its own atk row. Every whirlwind is a blank root (atk 690000001, tag 122 alone) →
# HitBulletID → the damaging child, and 圣风's old filter-122 points did hit the heal pulse whose own row has no tag (inferred,
# not isolated in game). So the charged chains' blank ancestors get their own blank row GALE_ROOT_ATK (690000001 + 246,
# GALE_ROOTS at the end) and the damaging children keep 246, whichever the engine reads. The 长风 ticks 600000082／1262721 also
# get byRate／byDmg 100 like the blank root (vanilla 15), so 烈风 is x2.07 on them either way; the previous tag 247 and its
# compensated x8.16 row 1262725 are gone (that row stays, inert, under its reservation).
GALE_ROOT_ATK = 1262725
GALE_FULL_BUFF = {'spEffectAtkPowerCorrectRate_byRate': 100, 'spEffectAtkPowerCorrectRate_byDmg': 100}
# the
# uncharged 长风 ticks 600000083／1262722 take it too, so every guardian whirlwind row takes buffs in full
# 暴风 alone = charged +35% like the uncharged; 烈风 1262553 puts
# 1262560 (skill damage x280/135) on for the charged whirlwind (c0000.hks GuardianV10Event) and drains stamina after it
# the skill weapon also has holy 150 now (圣风's rows below take it, nothing else does)
G_ATK_OVER = {1262540: dict({k: 135 for k in COR}, atkDarkCorrection=0, **GALE_TAG), 1262541: {'atkDarkCorrection': 0}}
for i, (src, mv, what) in G_ATK.items():
    clone('AtkParam_Pc', src, {'atkPhysCorrection': mv}, i, G_ATK_OVER.get(i, {}), name=f'夜咒 守护者树 {what}（{src} 副本）')
    want('AtkParam_Pc', i, f'天赋树 守护者 {what}（{src} 现值副本）')
# 风之领域's held field throws the 技艺's charged whirlwind
# (look 900009, 5 m) with each pull every 1.5 s (c0000.hks FiaV1FieldObserve -> emitter 1262551): own Atk 1262552 = ult damage
# (subCategory 123, so 重落 counts), x1.2 of the vanilla charged whirlwind, double poise damage, no gauge
clone('AtkParam_Pc', 600000050, {'atkPhysCorrection': 280}, 1262552,
      dict({k: 80 for k in COR}, subCategory1=123, ultimateChargeCorrection=0, atkSuperArmorCorrection=200),   # 120 -> 80
      name='夜咒 守护者树 风之领域 旋风（600000050 副本）')
want('AtkParam_Pc', 1262552, '天赋树 守护者 风之领域 旋风（600000050 现值副本）')
clone('Bullet', 30901001, {'hitRadius': 5, 'spEffectIDForShooter': 15000024}, 1262550,
      {'atkId_Bullet': 1262552, 'spEffectIDForShooter': 0, 'spEffectId0': -1, 'shootInterval': 1.5, 'dmgHitRecordLifeTime': 2},
      name='夜咒 守护者树 风之领域 旋风（30901001 副本）')   # fieldhit1123: the hold's 7204 fires it straight (every 1.5 s), one hit a target
want('Bullet', 1262550, '天赋树 守护者 风之领域 旋风（30901001 现值副本）')
emitter(1262551, 1262550, '守护者树 风之领域 旋风')
# (copy, source, source pins, overrides): parent bullets point at the copied hit bullets, hit bullets at the copied Atk rows;
# 长风's extension hit bullets keep the shared Atk 600000082／83 (改#19 rides with the relic), copies keep the stamina effects.
# the hit bullets put 1262558 (charged) / 1262559 (uncharged) on the shooter instead of FIA's drain / refill; c0000.hks
# GuardianV10Tick turns them into 15000024 (烈风) / 15000023 (回风)
G_BUL = [(1262541, 30901001, {'hitRadius': 5, 'spEffectIDForShooter': 15000024}, {'atkId_Bullet': 1262540, 'spEffectIDForShooter': 1262558}, '暴风 蓄力旋风 命中'),
         (1262540, 30901000, {'HitBulletID': 30901001}, {'HitBulletID': 1262541}, '暴风 蓄力旋风'),
         (1262543, 30901006, {'hitRadius': 4, 'spEffectIDForShooter': 15000023}, {'atkId_Bullet': 1262541, 'spEffectIDForShooter': 1262559}, '暴风 旋风 命中'),
         (1262542, 30901005, {'HitBulletID': 30901006}, {'HitBulletID': 1262543}, '暴风 旋风'),
         (1262545, 30901111, {'spEffectIDForShooter': 15000024}, {'spEffectIDForShooter': 1262558}, '暴风 长风蓄力追加 命中'),
         (1262544, 30901110, {'HitBulletID': 30901111}, {'HitBulletID': 1262545}, '暴风 长风蓄力追加'),
         (1262547, 30901116, {'spEffectIDForShooter': 15000023}, {'spEffectIDForShooter': 1262559}, '暴风 长风追加 命中'),
         (1262546, 30901115, {'HitBulletID': 30901116}, {'HitBulletID': 1262547}, '暴风 长风追加')]
for i, src, pins, over, what in G_BUL:
    clone('Bullet', src, pins, i, over, name=f'夜咒 守护者树 {what}（{src} 副本）')
    want('Bullet', i, f'天赋树 守护者 {what}（{src} 现值副本）')
G_BPC = {600000930: (600000050, 30901000, 1262540), 600000931: (600000055, 30901005, 1262542),
         600000932: (600000084, 30901110, 1262544), 600000933: (600000086, 30901115, 1262546)}
for i, (src, ref, new) in G_BPC.items():
    clone('BehaviorParam_PC', src, {'refType': 1, 'refId': ref}, i, {'refId': new, 'behaviorJudgeId': i % 1000},
          name=f'夜咒 守护者树 暴风 判定 {6000 + i % 1000}（{src} 副本）')
    want('BehaviorParam_PC', i, f'天赋树 守护者 暴风 私有判定 {6000 + i % 1000}（{src} 副本，a686 旋风用）')
# 重落 1262530: ult damage x1.2 (a copy of the ult card 8972030, same subCategory 123 filter); c0000.hks also pays the 25 refund with it
RATE = ('physicsAttackRate', 'magicAttackRate', 'fireAttackRate', 'thunderAttackRate', 'darkAttackRate')
clone('SpEffectParam', 8972030, {'magicSubCategoryChange1': 123, 'spEffectTextId_1': 8972030}, 1262530,
      dict({k: 1.2 for k in RATE}, spEffectTextId_1=-1, saveCategory=-1), name='夜咒 守护者树 重落（绝招伤害 +20%）')
want('SpEffectParam', 1262530, '天赋树 守护者 重落 绝招伤害（8972030 副本）')
# 风之领域 1262531: the field's once-a-second hit (bullet 89103007, 15 m) comes from c0000.hks FiaV1FieldPulse instead of the shared
# vanilla field bullet 30901040
emitter(1262535, 89103007, '守护者树 风之领域 领域伤害')
# ---------------------------------------------------------------- 守护者
for i, nm in ((1262558, '暴风 蓄力旋风命中（HKS 读）'), (1262559, '暴风 旋风命中（HKS 读）')):
    clone('SpEffectParam', 9778500, {'stateInfo': 0, 'isDisableNetSync': 0}, i, {'isDisableNetSync': 1, 'effectEndurance': 0.5},
          name=f'夜咒 守护者树 {nm}')
    want('SpEffectParam', i, f'天赋树 守护者 {nm}（9778500 副本）')
# no window any more; c0000.hks GuardianG6Keep holds it while 烈风 is lit and it only matches GALE_TAG 246

clone('SpEffectParam', 8972033, {'magicSubCategoryChange1': 122, 'spEffectTextId_1': 8972033}, 1262560,
      dict({k: round(250 / 135, 4) for k in RATE}, effectEndurance=-1, magicSubCategoryChange1=GALE_TAG['subCategory2'],
           spEffectTextId_1=-1, saveCategory=-1, isDisableNetSync=1),
      name='夜咒 守护者树 烈风 蓄力旋风伤害（×250/135，只认蓄力旋风 246，HKS 常挂）')
want('SpEffectParam', 1262560, '天赋树 守护者 烈风 蓄力旋风伤害（8972033 副本）')
# the previous 长风 row; unused  (nothing holds it), inert under its reservation
clone('SpEffectParam', 8972033, {'magicSubCategoryChange1': 122, 'spEffectTextId_1': 8972033}, 1262725,
      dict({k: 1 for k in RATE}, effectEndurance=-1, magicSubCategoryChange1=0, spEffectTextId_1=-1, saveCategory=-1, isDisableNetSync=1),
      name='夜咒 守护者树 烈风 长风持续旋风（g9e 起不用，无效果）')
want('SpEffectParam', 1262725, '天赋树 守护者 烈风 长风持续旋风伤害（8972033 副本）')
# 孤注 tier n = the stamina // 10 at the throw (烈风 drains it
# all), skill damage x(1 + 0.03 n) on the charged-whirlwind tag only, one at a time (c0000.hks GuardianG9AllIn). 40 tiers = 400
# stamina, far past any pool (Lv15 guardian 124: endurance 38 on CalcCorrectGraph 104); above it stays on the top tier.
ALLIN_TIERS = 40
for n in range(1, ALLIN_TIERS + 1):
    clone('SpEffectParam', 8972033, {'magicSubCategoryChange1': 122, 'spEffectTextId_1': 8972033}, 1262726 + n,
          dict({k: round(1 + 0.03 * n, 4) for k in RATE}, effectEndurance=-1, magicSubCategoryChange1=GALE_TAG['subCategory2'],
               spEffectTextId_1=-1, saveCategory=-1, isDisableNetSync=1),
          name=f'夜咒 守护者树 孤注 {n * 10} 精力（蓄力旋风伤害 +{3 * n}%，HKS 挂）')
    want('SpEffectParam', 1262726 + n, f'天赋树 守护者 孤注 {n * 10} 精力档（8972033 副本）')
# 双戟 on two same starting weapons: the dual halberd clips' defence row without its 45040 gate, held by c0000.hks while attacking
clone('SpEffectParam', 15000028, {'stateInfo': 45016, 'invocationConditionsStateChange1': 45040}, 1262561,
      {'stateInfo': 0, 'invocationConditionsStateChange1': 0, 'effectEndurance': 30, 'isDisableNetSync': 1},
      name='夜咒 守护者树 双戟 双持同类武器攻击时减伤（15000028 副本，HKS 挂／去）')
want('SpEffectParam', 1262561, '天赋树 守护者 双戟 双持同类武器（15000028 副本）')
# 戟风 on the other starting weapons: a full charge throws the relic's halberd whirlwind (c0000.hks GuardianV10Tick)
emitter(1262557, 30901145, '守护者树 戟风 其它武器旋风')
# per heal-aura bullet (30901188, every 0.3 s) 1% + 6 -> 3% + 6 (= 10%/s + 20/s; vanilla 10%/s + 12/s)
edit('SpEffectParam', 7012002, {'changeHpRate': -1, 'changeHpPoint': -6}, {'changeHpRate': -3})
# 15%
edit('AtkParam_Pc', 89101005, {'atkPhysCorrection': 13}, {k: 15 for k in COR})
# cut this pulse to 5 m to match the whirlwind look; back to 15 m, the look grows

# vanilla tags the dagger chain finishers (subCategory 104) with 7010702 (-> 7010703, gated on the relic's stateInfo 2018);
# the other starting weapons' finishers (刺剑 500, 曲剑 714, 刀 900, 钩爪 2200) and the generic dagger's (100) get it too
for rid in (100050, 100250, 100450, 500050, 500250, 500450, 500836, 714050, 714250, 714450, 900040, 900240, 900440,
            2200050, 2200250, 2200450):
    edit('AtkParam_Pc', rid, {'spEffectId1': -1, 'subCategory1': 104}, {'spEffectId1': 7010702})
# base back to vanilla: shared rows the FIA edited in place
for prm, rid, pins, over in [
        ('AtkParam_Pc', 600000050, {'atkPhysCorrection': 280, 'knockbackDist': -6},
         {'atkPhysCorrection': 100, 'atkMagCorrection': 100, 'atkFireCorrection': 100, 'atkThunCorrection': 100, 'atkDarkCorrection': 0,
          'knockbackDist': -4.5, **GALE_TAG}),
        ('AtkParam_Pc', 600000055, {'atkPhysCorrection': 135, 'knockbackDist': -6},
         {'atkPhysCorrection': 100, 'atkMagCorrection': 100, 'atkFireCorrection': 100, 'atkThunCorrection': 100, 'atkDarkCorrection': 0,
          'knockbackDist': -4.5}),
        ('Bullet', 30901001, {'hitRadius': 5, 'spEffectIDForShooter': 15000024}, {'hitRadius': 0.1, 'hitRadiusMax': 4.5, 'spEffectIDForShooter': 0}),
        ('Bullet', 30901006, {'hitRadius': 4, 'spEffectIDForShooter': 15000023}, {'hitRadius': 0.1, 'hitRadiusMax': 3.5, 'spEffectIDForShooter': 0}),
        ('Bullet', 30901111, {'spEffectIDForShooter': 15000024}, {'spEffectIDForShooter': 0}),   # sfx stays (look = base; also a new
        ('Bullet', 30901116, {'spEffectIDForShooter': 15000023}, {'spEffectIDForShooter': 0}),   # sfx id would overflow the bullet sfx table)
        ('AtkParam_Pc', 700000065, {'atkPhysCorrection': 300, 'dmgLevel': 9},
         {'atkPhysCorrection': 250, 'atkMagCorrection': 250, 'atkFireCorrection': 250, 'atkThunCorrection': 250, 'atkDarkCorrection': 250,
          'dmgLevel': 10}),
        ('Bullet', 30901040, {'intervalCreateBulletId': 89103007}, {'intervalCreateBulletId': -1, 'intervalCreateTimeMin': 0, 'intervalCreateTimeMax': 0}),
        # 15000017 (stateInfo 2264 = the 钢铁反击 relic's 7033402) rode on every 守护者 each second; now only the relic gives 2264
        ('SpEffectParam', 15000015, {'cycleOccurrenceSpEffectId': 15000017}, {'cycleOccurrenceSpEffectId': -1})]:
    edit(prm, rid, pins, over)
# 回原版: 女爵 绝招隐身 25 -> 15 s (改#3; 长幕 gives the 25 back)
edit('SpEffectParam', 703500, {'stateInfo': 600, 'effectEndurance': 25}, {'effectEndurance': 15})
# 回原版: 追踪者 技艺次数 2 -> 1 (HeroParam 1; the generic relic 7033200 still adds one)
edit('HeroParam', 1, {'characterAbilityUsageCount': 2}, {'characterAbilityUsageCount': 1})
# ---------------------------------------------------------------- HeroStatusParam: the new 转职 rows
for r in S['heroStatus']:
    if r['id'] in HSP:
        assert r['id'] in (309200, 309201, 309300, 309301), r   # 送葬者's, already in t4
        continue
    src = HSP[r['src']]
    clone('HeroStatusParam', r['src'], {'totalLevel': src['totalLevel']}, r['id'], dict(r['set']), name=r['name'])
    want('HeroStatusParam', r['id'], r['name'])

VANILLA = {   # row: {stat: (now, vanilla)}
    20002: {'statDexterity': (30, 26)}, 20003: {'statDexterity': (36, 31)},
    60002: {'statMind': (33, 28)}, 60003: {'statMind': (36, 31)},
    90001: {'statEndurance': (6, 5)}, 90002: {'statEndurance': (9, 22), 'statDexterity': (30, 15)},
    90003: {'statEndurance': (12, 25), 'statDexterity': (33, 18)},
}
after = {i: dict(c) for i, c in HSP.items()}
for rid, ch in VANILLA.items():
    for s, (now, van) in ch.items():
        assert HSP[rid][s] == now, (rid, s, HSP[rid][s])
        after[rid][s] = van
panel = []
for b in sorted({rid // 10 * 10 for rid in VANILLA}):
    l2, l12, l15 = after[b + 1], after[b + 2], after[b + 3]
    for k, lv in ((4, 26), (5, 30)):   # build_reg.py, from the values after the edit
        for s in STATS:
            slope = (l15[s] - l12[s]) / 3 if l12[s] >= l2[s] else (l15[s] - l2[s]) / 13
            after[b + k][s] = max(l15[s], min(127, round(l15[s] + (lv - 15) * slope)))
    for k in range(6):
        over = {s: after[b + k][s] for s in STATS if after[b + k][s] != HSP[b + k][s]}
        if over:
            edit('HeroStatusParam', b + k, {s: HSP[b + k][s] for s in over}, over)
            panel.append((b + k, {s: (HSP[b + k][s], v) for s, v in over.items()}))

INIT = {'baseVit': (15, 13), 'baseWil': (8, 10), 'baseEnd': (15, 12), 'baseDex': (20, 12), 'baseMag': (6, 9), 'baseFai': (9, 7), 'baseLuc': (6, 10)}
edit('CharaInitParam', 50700, {k: a for k, (a, _) in INIT.items()}, {k: b for k, (_, b) in INIT.items()})

# 能力 pick, EldenNRVariantUpdatePassiveEffects); the vanilla heads had no resident effect. 9750000 攻击 67 → 62 (vanilla).
WILL = {707095, 707097, 707098}
RES = ('residentSpEffectId', 'residentSpEffectId2', 'residentSpEffectId3')
heads = []
for r in json.loads((D / 'inv' / 'prot-resident.json').read_text(encoding='utf-8-sig'))['rows']:
    c = {x['internalName']: x['value'] for x in r['cells']}
    if WILL & {c[k] for k in RES}:
        edit('EquipParamProtector', r['id'], {k: c[k] for k in RES}, {k: -1 for k in RES if c[k] in WILL})
        heads.append(r['id'])
edit('EquipParamWeapon', 9750000, {'attackBasePhysics': 67}, {'attackBasePhysics': 62})
# ---------------------------------------------------------------- 送葬者

# body reappears: 1262548 (1260256's 0.344 s wait) -> 1262549 (1260214's 1 s burst row under its own id, so the first burst's row
# being still on does not reject it). The plain roll keeps 1260256 -> 1260214.
clone('SpEffectParam', 1260256, {'replaceSpEffectId': 1260214}, 1262548, {'replaceSpEffectId': 1262549},
      name='夜咒 圣光残影 闪烁现身时圣光爆发（0.344 秒后 → 1262549）')
want('SpEffectParam', 1262548, '天赋树 送葬者 圣光残影 现身爆发等待（1260256 副本）')
clone('SpEffectParam', 1260214, {'behaviorId': 1260214, 'stateInfo': 275}, 1262549, {},
      name='夜咒 圣光残影 闪烁现身时圣光爆发（1 秒内不重复）')
want('SpEffectParam', 1262549, '天赋树 送葬者 圣光残影 现身爆发（1260214 副本）')
# 终末葬仪 the kill listener covers the whole 绝招 (c0000.hks clears it 2 s after), the kill only
# marks 1260081 and c0000.hks gives 1260082 (gauge 100) once the 绝招 is over (NCUTUltRefillTick)
edit('SpEffectParam', 1260080, {'effectEndurance': 3, 'applyIdOnGetSoul': 1260081}, {'effectEndurance': 8},
     name='夜咒 终末葬仪 绝招期间击杀监听（8 秒，绝招结束 2 秒后由 HKS 清掉）')
edit('SpEffectParam', 1260081, {'effectEndurance': 1.5, 'replaceSpEffectId': 1260082}, {'effectEndurance': 1, 'replaceSpEffectId': -1},
     name='夜咒 终末葬仪 绝招击杀标记（HKS 在绝招结束后挂 1260082）')
# 死亡接力 0.1 s with no interval added the gauge every frame; one shot like the native gauge rows
edit('SpEffectParam', 1260209, {'ultimateArtGauge': 25}, {'effectEndurance': 0})


# 无赖 不灭战意: the stack table was +3% then x1.02 a stack (15 = +34.6%); now +3% a stack as the node says (15 = +45%)
for n in range(1, 16):
    edit('SpEffectParam', 7031500 + n, {}, {k: round(1 + 0.03 * n, 4) for k in RATE})

# 30 s cap, c0000.hks (FiaV12HuntTick) clears it when her stealth ends
edit('SpEffectParam', 7032702, {'effectEndurance': 12.5}, {'effectEndurance': 30})
# 复仇者 并肩: Helen 2 HP a second -> 1% + 5; Sebastian also cuts physical damage (only the four elements before)
edit('SpEffectParam', 7220000, {'changeHpPoint': -2}, {'changeHpPoint': -5, 'changeHpRate': -1})
edit('SpEffectParam', 7220002, {'magicDamageCutRate': 0.8},
     {k: 0.8 for k in ('neutralDamageCutRate', 'slashDamageCutRate', 'blowDamageCutRate', 'thrustDamageCutRate')})
# 隐士 血祭: +16% -> +25% (costs 20% HP and a bleed)
edit('SpEffectParam', 7032903, {'physicsAttackRate': 1.16}, {k: 1.25 for k in RATE})
# 学者 连结侵蚀: 15 a second -> 0.25% + 20; 0.15% + 20
edit('SpEffectParam', 7036401, {'changeHpPoint': 15}, {'changeHpPoint': 20, 'changeHpRate': 0.15})
# 执行者 水鸟之舞: 331800..331803 need condition 2043 (the Malenia mod's relic flag; ours = 咆哮回血's), which nothing supplies with
# 水鸟回旋, so the node did nothing. Private copies without it (and 6 s instead of 0: the mod put the originals on from the clip's
# TAE, ours go on from c0000.hks for 6 s from the ultimate's start, 9778514)
for k in range(4):
    clone('SpEffectParam', 331800 + k, {'invocationConditionsStateChange1': 2043}, 1262562 + k,
          {'invocationConditionsStateChange1': 0, 'isDisableNetSync': 1, 'effectEndurance': 6}, name=f'夜咒 执行者树 水鸟之舞 {k + 1}（{331800 + k} 副本，HKS 挂／去）')
    want('SpEffectParam', 1262562 + k, f'天赋树 执行者 水鸟之舞 {k + 1}（{331800 + k} 副本）')
# ---------------------------------------------------------------- 改# split
# state rows: copies of 9778500 carrying a stateInfo nothing else uses (the mod's own 65000..65003 are the 隐士 shields'); synced so
# a teammate's copy passes the same conditions
for i, st, nm in ((1262571, 65004, '隐士树 元素护盾'), (1262575, 65005, '执行者树 弹反蓄能')):
    assert i not in SP_IDS, i
    clone('SpEffectParam', 9778500, {'stateInfo': 0, 'isDisableNetSync': 0}, i, {'stateInfo': st}, name=f'夜咒 {nm}（状态 {st}）')
    want('SpEffectParam', i, f'天赋树 {nm} 状态行（9778500 副本，stateInfo {st}）')
# 隐士 元素护盾: the four shield roots (bullet shooter rows, the 雷圣 delay chain 99830038/39 and any spell) only take with the node
for rid in (99830003, 99830006, 99830011, 99830014):
    edit('SpEffectParam', rid, {'invocationConditionsStateChange1': 0}, {'invocationConditionsStateChange1': 65004})
# 执行者 弹反蓄能: 707055／707056 (native parry success) back to vanilla (no gauge, no follow-up); their follow-up is now a private
# gauge row (+20 / strong +35, then 707072 as before) that only takes with the node
for src, new, nm in ((707055, 1262578, '弹反'), (707056, 1262579, '强弹反')):
    gauge = 20 if src == 707055 else 35
    clone('SpEffectParam', src, {'ultimateArtGaugeRecovery': gauge, 'replaceSpEffectId': 707072}, new,
          {'stateInfo': 0, 'accumuVal': 0, 'spCategory': 0, 'invocationConditionsStateChange1': 65005},
          name=f'夜咒 执行者树 弹反蓄能 {nm}（{src} 副本，要状态 65005）')
    want('SpEffectParam', new, f'天赋树 执行者 弹反蓄能 {nm}（{src} 副本）')
    edit('SpEffectParam', src, {'ultimateArtGaugeRecovery': gauge, 'replaceSpEffectId': 707072},
         {'ultimateArtGaugeRecovery': 0, 'replaceSpEffectId': new})
# 执行者 影兽 hit teammates its roar / slam carriers (AtkParam_Npc 9778601/02, no damage of their own) only put the
# 命定之死 burn 9778607 on, and that row takes on players and friends (the 力量 sword enchant shares it). A beast-only copy that
# takes on enemies only, like the beast's fire burn 15000013
clone('SpEffectParam', 9778607, {'effectTargetFriend': 1, 'effectTargetPlayer': 1}, 1262577,
      {'effectTargetFriend': 0, 'effectTargetPlayer': 0}, name='夜咒 执行者 影兽 命定之死（9778607 副本，只对敌人）')
want('SpEffectParam', 1262577, '执行者 影兽 命定之死（9778607 副本，只对敌人）')
for rid in (9778601, 9778602):
    edit('AtkParam_Npc', rid, {'spEffectId0': 9778607}, {'spEffectId0': 1262577})
# ----------------------------------------------------------------
# 无赖 碑震 1262582: the totem's 2 s damage (root 9489703／06 -> 9489704／07 look -> 9489705／08, 18 m) came from FIA's link on
# the native totem bullets 30904001／30904201. The roots stay (Core watches atk 9489780 for 碑顶) but stop emitting; the damage now
# rides a private copy of the drop (judges 7201／7202 -> 30904000／30904200 copies -> 30904001／201 copies -> private roots with
# a zero atk Core doesn't watch -> the same 9489704..08). guardian_tae.py clones a904_640000's judge events 7200／7240 with
# StateInfo 31270／31271; c0000.hks puts those state rows on while the node is lit and the native 2256 (7310002) / 2113
# (7310001) state is on, so the private chain falls exactly when the native totem does.
clone('AtkParam_Pc', 9489780, {'atkPhysCorrection': 0}, 1262585, {}, name='夜咒 无赖树 碑震 私有根（9489780 副本，Core 不认）')
want('AtkParam_Pc', 1262585, '天赋树 无赖 碑震 私有根攻击（9489780 副本）')
for root, look, proot, p1, src1, p0, src0, bpc, srcb, st, srow, nm in (
        (9489703, 9489704, 1262586, 1262588, 30904001, 1262590, 30904000, 700000201, 700000200, 31270, 1262592, '墓碑'),
        (9489706, 9489707, 1262587, 1262589, 30904201, 1262591, 30904200, 700000202, 700000240, 31271, 1262593, '长碑')):
    clone('Bullet', root, {'intervalCreateBulletId': look, 'atkId_Bullet': 9489780}, proot, {'atkId_Bullet': 1262585, 'seId_Bullet1': -1},
          name=f'夜咒 无赖树 碑震 {nm} 伤害根（{root} 副本）')
    want('Bullet', proot, f'天赋树 无赖 碑震 {nm} 伤害根（{root} 副本）')
    edit('Bullet', root, {'intervalCreateBulletId': look, 'intervalCreateTimeMin': 2, 'intervalCreateTimeMax': 2},
         {'intervalCreateBulletId': -1, 'intervalCreateTimeMin': 0, 'intervalCreateTimeMax': 0})
    clone('Bullet', src1, {'intervalCreateBulletId': root, 'atkId_Bullet': 700000200}, p1,
          {'intervalCreateBulletId': proot, 'atkId_Bullet': 1262585, 'HitBulletID': -1, 'hitRadius': 0, 'hitRadiusMax': 0},
          name=f'夜咒 无赖树 碑震 {nm} 落点（{src1} 副本）')
    want('Bullet', p1, f'天赋树 无赖 碑震 {nm} 落点（{src1} 副本）')
    clone('Bullet', src0, {'HitBulletID': src1}, p0, {'HitBulletID': p1}, name=f'夜咒 无赖树 碑震 {nm} 下落（{src0} 副本）')
    want('Bullet', p0, f'天赋树 无赖 碑震 {nm} 下落（{src0} 副本）')
    clone('BehaviorParam_PC', srcb, {'refType': 1, 'refId': src0}, bpc, {'refId': p0, 'behaviorJudgeId': bpc % 1000},
          name=f'夜咒 无赖树 碑震 {nm} 判定 {7000 + bpc % 1000}（{srcb} 副本）')
    want('BehaviorParam_PC', bpc, f'天赋树 无赖 碑震 {nm} 私有判定 {7000 + bpc % 1000}（{srcb} 副本，a904 绝招用）')
    clone('SpEffectParam', 9778500, {'stateInfo': 0, 'isDisableNetSync': 0}, srow, {'stateInfo': st, 'effectEndurance': 4},
          name=f'夜咒 无赖树 碑震 {nm}（状态 {st}）')
    want('SpEffectParam', srow, f'天赋树 无赖 碑震 {nm} 状态行（9778500 副本，stateInfo {st}）')
# 无赖 狂怒 1262583: FIA turned 好胜心 (704300..302: HP 25 % -> all attack x1.5 for 10 s, once per dip) into HP 51 % -> physical
# x1.25 every second. 好胜心 goes back to vanilla; the node is a private root (no HP gate, ticks every second) whose tick is the
# FIA x1.25 row (HP 51 %, 2 s). Under 25 % both apply (they stack: spCategory 20).
clone('SpEffectParam', 704300, {'conditionHp': 51, 'cycleOccurrenceSpEffectId': 704301, 'replaceSpEffectId': 704302}, 1262583,
      {'conditionHp': -1, 'cycleOccurrenceSpEffectId': 1262584, 'replaceSpEffectId': -1, 'saveCategory': -1, 'stateInfo': 0},
      name='夜咒 无赖树 狂怒（704300 现值副本）')
want('SpEffectParam', 1262583, '天赋树 无赖 狂怒（704300 现值副本）')
clone('SpEffectParam', 704301, {'conditionHp': 51, 'physicsAttackRate': 1.25}, 1262584, {}, name='夜咒 无赖树 狂怒 增益（704301 现值副本）')
want('SpEffectParam', 1262584, '天赋树 无赖 狂怒 增益（704301 现值副本）')
edit('SpEffectParam', 704300, {'conditionHp': 51, 'motionInterval': 1, 'effectEndurance': -1},
     {'conditionHp': 25, 'motionInterval': 0, 'effectEndurance': 0})
edit('SpEffectParam', 704301, {'conditionHp': 51, 'motionInterval': 1, 'effectEndurance': 2, 'physicsAttackRate': 1.25, 'vfxId': 6202001},
     dict({k: 1.5 for k in RATE}, conditionHp=-1, motionInterval=0, effectEndurance=10, vfxId=503620))
# 隐士 吸收回复 1262596: the absorb follow-ups (99830020／25／30／34) all end in 99830002 (2 s of HP / FP); it only takes with the node
clone('SpEffectParam', 9778500, {'stateInfo': 0, 'isDisableNetSync': 0}, 1262596, {'stateInfo': 65006}, name='夜咒 隐士树 吸收回复（状态 65006）')
want('SpEffectParam', 1262596, '天赋树 隐士树 吸收回复 状态行（9778500 副本，stateInfo 65006）')
edit('SpEffectParam', 99830002, {'invocationConditionsStateChange1': 0}, {'invocationConditionsStateChange1': 65006})
# 执行者 the beast form follows the mood again;
# 日兽强化／影兽强化 give the beast its private clips (beam, slam heal zones, fire, 命定之死) and the hit heal. The beast actor
# (c0010) reads that from a message the player wears when it is created, like the form messages 15000112／113 (c9997.hks)
clone('SpEffectParam', 15000112, {'stateInfo': 0, 'effectEndurance': 2}, 1262580, {}, name='夜咒 执行者树 兽形强化 消息（15000112 副本）')
want('SpEffectParam', 1262580, '天赋树 执行者 兽形强化 消息（15000112 副本）')
# the 15 m fog 900012 (a686 610010／11 TAE) already fits; the foot bands 900104

# 89104010 is only used by 15000098 (the hold's lease).
edit('SpEffectVfxParam', 89104010, {'midstSfxId': 900104, 'midstDmyId': 900}, {'midstSfxId': 89104902})
# SpEffect-fired bullets get no weapon attack power (旋风 1262552 = 0 -> 1 a hit,
# 领域伤害 89101005 = flat 2). Both ride the hold loop's TAE again, as FIA's field did (judge 7090 -> 30901040, interval 1 s ->
# 89103007): guardian_tae.py clones a686 610010／11's continuous 7090 event as 7203 (hit) and 7204 (whirlwind), StateInfo 31272;
# c0000.hks FiaV1FieldPulse keeps 31272 on while 风之领域 1262531 is lit and no longer fires 1262535／1262551.
# The held event re-fires its bullet every shootInterval: a carrier lives 0.6 s and makes one child at 0.5 s, so one hit a second,
# one whirlwind every 1.5 s (FIA's 30901040: every 1 s, 2 s life, a child each second -> overlapping).

# whirlwind hit the same target again and again (×67 on a dummy for one hold; the carrier is a copy of the aura with a 0.1 s hit
# record, the 0.1 s field hit was too short to show it). 7203／7204 now fire 89103007／1262550 straight, the way the vanilla relic
# auras (7808 -> 30901188, shootInterval 0.3) do; the carriers 1262598／1262599 stay as unused rows (no layout change).
clone('SpEffectParam', 9778500, {'stateInfo': 0, 'isDisableNetSync': 0}, 1262597, {'stateInfo': 31272, 'effectEndurance': 4},
      name='夜咒 守护者树 风之领域（状态 31272）')
want('SpEffectParam', 1262597, '天赋树 守护者 风之领域 状态行（9778500 副本，stateInfo 31272）')
for bid, child, t, bpc, nm in ((1262598, 89103007, 1, 700000203, '领域伤害'), (1262599, 1262550, 1.5, 700000204, '旋风')):
    clone('Bullet', 30901040, {'atkId_Bullet': 700000090, 'hitRadius': 15, 'spEffectId0': 701510}, bid,
          {'atkId_Bullet': 1262585, 'spEffectId0': -1, 'hitRadius': 0, 'shootInterval': t, 'life': 0.6, 'intervalCreateBulletId': child,
           'intervalCreateTimeMin': 0.5, 'intervalCreateTimeMax': 0.5}, name=f'夜咒 守护者树 风之领域 {nm} 载体（30901040 副本）')
    want('Bullet', bid, f'天赋树 守护者 风之领域 {nm} 载体（30901040 副本，每 {t} 秒 → {child}）')
    clone('BehaviorParam_PC', 700000090, {'refType': 1, 'refId': 30901040}, bpc, {'refId': child, 'behaviorJudgeId': bpc % 1000},
          name=f'夜咒 守护者树 风之领域 {nm} 判定 {7000 + bpc % 1000}（700000090 副本）')
    want('BehaviorParam_PC', bpc, f'天赋树 守护者 风之领域 {nm} 私有判定 {7000 + bpc % 1000}（700000090 副本，a686 长按用）')
edit('Bullet', 89103007, {'shootInterval': 0}, {'shootInterval': 1})   # fieldhit1123: 7203 fires the field hit straight, once a second
# fieldhit1123 the hold's pull pulse every 1.5 s (c0000.hks FiaV1FieldObserve
# -> 15000099 -> behavior 89102012 -> bullet 89103022, 12 m, Atk 89101021 = 1 damage, knockback -0.65) fires nothing now; the
# whirlwind's own hit still pulls (1262552 knockbackDist -6, 5 m). Only that HKS line adds 15000099.
edit('SpEffectParam', 15000099, {'behaviorId': 89102012}, {'behaviorId': -1})
# 精准格挡回血's heal 707072 (the Malenia mod's unused row) waits on state 2294,
# which only two non-player rows (45734／46097) give, so it never healed. c0000.hks EldenNRExecJustGuard adds this copy instead.
clone('SpEffectParam', 707072, {'changeHpRate': -1.5, 'changeStaminaRate': -5, 'invocationConditionsStateChange2': 2294}, 1262600,
      {'invocationConditionsStateChange2': 0, 'poisonInflictRate': 1}, name='夜咒 执行者树 精准格挡回血 回复（707072 副本，无状态门）')   # clones read the input row
want('SpEffectParam', 1262600, '天赋树 执行者 精准格挡回血 回复（707072 副本，无状态门）')
# 双持 on two same 矛／大矛／大剑／大槌／大斧 ends the 3-hit dual chain
# (a25／a32／a35／a36／a37／a86／a967 34020) with a whirlwind. The dual halberds' own one (a688 34020 type 67 -> 15000032 ... ->
# 89103006, flat 20) is halberd-only, so guardian_tae.py clones a type 2 event (judge 7206, StateInfo 31273; 700000205 is native) into those clips:
# weapon attack power, the FIA whirlwind's look 900010 (already a player-bullet sfx: no new id). c0000.hks GuardianV10Tick keeps
# 1262601 (31273) on while the node is lit and both hands hold the same such weapon.
clone('SpEffectParam', 9778500, {'stateInfo': 0, 'isDisableNetSync': 0}, 1262601, {'stateInfo': 31273, 'effectEndurance': 4},
      name='夜咒 守护者树 双持 收尾旋风（状态 31273）')
want('SpEffectParam', 1262601, '天赋树 守护者 双持 收尾旋风 状态行（9778500 副本，stateInfo 31273）')
clone('AtkParam_Pc', 600000089, {'atkPhysCorrection': 60}, 1262603, {k: 50 for k in COR}, name='夜咒 守护者树 双持 收尾旋风（600000089 副本）')
want('AtkParam_Pc', 1262603, '天赋树 守护者 双持 收尾旋风（600000089 现值副本，武器 50%）')
clone('Bullet', 89103006, {'atkId_Bullet': 89101004, 'hitRadius': 4, 'sfxId_Bullet': 900010}, 1262602, {'atkId_Bullet': 1262603},
      name='夜咒 守护者树 双持 收尾旋风（89103006 副本）')
want('Bullet', 1262602, '天赋树 守护者 双持 收尾旋风（89103006 副本）')
clone('BehaviorParam_PC', 700000090, {'refType': 1, 'refId': 30901040}, 700000206, {'refId': 1262602, 'behaviorJudgeId': 206},
      name='夜咒 守护者树 双持 收尾旋风 判定 7206（700000090 副本）')
want('BehaviorParam_PC', 700000206, '天赋树 守护者 双持 收尾旋风 私有判定 7206（700000090 副本，双持第三段用）')
# 执行者 平静 heals on every melee hit (HKS ExecutorMindTick); the release slash
# keeps 9778642's 2 %
clone('SpEffectParam', 9778642, {'changeHpRate': -2}, 1262605, {'changeHpRate': -1}, name='夜咒 执行者 平静 命中回血 1%（9778642 副本）')
want('SpEffectParam', 1262605, '天赋树 执行者 平静 命中回血 1%（9778642 副本）')
# 不祥圣咏 incantations x1.3 -> x1.2 (the trance-long row HKS holds)
edit('SpEffectParam', 1260160, {'iconId': 20407, 'spEffectTextId_1': 1260340},
     {k: 1.2 for k in ('physicsAttackRate', 'magicAttackRate', 'fireAttackRate', 'thunderAttackRate', 'darkAttackRate')},
     name='夜咒 不祥圣咏 恍惚期间祷告伤害 ×1.2（HKS 挂／去）')   # Match the label to the 1.2 multiplier.
# every
# 送葬者 extra hit staggers small (dmgLevel 1) with less poise / guard damage and no push. Was: dodge bursts and 震荡 =
# 12064105's explosion knockdown (7, poise 16.8, guard 251, push 1); spears 3 / guard 600; 琉璃迸裂 3 / poise 20 x600 / push 1.5
SMALL = {1260214: ('夜咒 圣光残影 圣 100（Core 按信仰／力气补正，小硬直）', {'dmgLevel': 7}, {'atkSuperArmor': 5, 'atkStam': 50, 'knockbackDist': 0}),
         1260243: ('夜咒 血影割裂 物理 55（Core 按力气／感应补正，小硬直）', {'dmgLevel': 7}, {'atkSuperArmor': 5, 'atkStam': 50, 'knockbackDist': 0}),
         1260133: ('夜咒 黄金震荡 圣 150（Core 按信仰／力气补正，小硬直）', {'dmgLevel': 7}, {'atkSuperArmor': 10, 'atkStam': 100, 'knockbackDist': 0}),
         1260135: ('夜咒 猩红震荡 物理 80（Core 按力气／感应补正，小硬直）', {'dmgLevel': 7}, {'atkSuperArmor': 10, 'atkStam': 100, 'knockbackDist': 0}),
         1260240: ('夜咒 圣枪 一击 圣 440（小硬直）', {'dmgLevel': 3, 'atkStam': 600}, {'atkStam': 150, 'knockbackDist': 0}),
         1260242: ('夜咒 猩红枪 一击 物理 210（小硬直）', {'dmgLevel': 8, 'atkStam': 0}, {}),
         1260075: ('夜咒 琉璃迸裂 碎片迸射（物理 350，小硬直）', {'dmgLevel': 3, 'atkBehaviorId': 12},
                   {'atkSuperArmor': 10, 'atkSuperArmorCorrection': 0, 'knockbackDist': 0, 'atkBehaviorId': 0})}
for rid, (name, pins, over) in SMALL.items():
    edit('AtkParam_Pc', rid, pins, dict(over, dmgLevel=1), name=name)
# 力灵 stacks glass x1.2, its successive x1.35, 强化 x1.1, 舍身之誓 x1.4 and 背水 x1.2 (舍身's
# HP cost always switches 背水 on) = x2.99. 舍身之誓 +4% -> +2.5% per 10% HP (full HP +40% -> +25%), 背水 x1.2 -> x1.15,
# 琉璃之刃 successive x1.35 -> x1.3 (its row on top of the glass x1.2: 1.125 -> 1.3 / 1.2)
POWER = ('physicsAttackPowerRate', 'magicAttackPowerRate', 'fireAttackPowerRate', 'thunderAttackPowerRate', 'darkAttackPowerRate')
for k in range(1, 11):
    edit('SpEffectParam', 1260063 + k, {'iconId': 20406, 'effectEndurance': 15, 'spEffectTextId_1': 1260356},
         {f: round(1 + 0.025 * k, 4) for f in POWER}, name=f'夜咒 舍身之誓 {k} 档：失去 {9 * k}% 最大血量，15 秒攻击力 +{2.5 * k:g}%')
edit('SpEffectParam', 1260092, {'conditionHp': 40, 'spEffectTextId_1': 1260346},
     {k: 1.15 for k in ('physicsAttackRate', 'magicAttackRate', 'fireAttackRate', 'thunderAttackRate', 'darkAttackRate')},
     name='夜咒 背水 玻璃恍惚期间血量偏低攻击力 ×1.15（原生 8660002 副本，HKS 挂／去）')
edit('SpEffectParam', 1260093, {'iconId': 20406, 'spEffectTextId_1': 1260347}, {f: 1.0833333 for f in POWER},
     name='夜咒 琉璃之刃 玻璃恍惚持续攻击 ×1.2 → ×1.3（HKS 挂／去）')

# glass damage taken x1.2 -> x1.3 (tap 9489601, enhanced 1260047); 琉璃之躯 1260090 takes it to x1.1 instead of x1.0 (1.1 / 1.3);
# a broken 强化玻璃 layer grows back after 6 s instead of 4 (the timer row HKS NCUTGlassLayerTick waits on).
CUT = ('slashDamageCutRate', 'blowDamageCutRate', 'thrustDamageCutRate', 'neutralDamageCutRate', 'magicDamageCutRate', 'fireDamageCutRate',
       'thunderDamageCutRate', 'darkDamageCutRate')
for rid in (9489601, 1260047):   # pins: ints (float 1.2 is not exact)
    edit('SpEffectParam', rid, {'iconId': 20406, 'spCategory': 201, 'categoryPriority': 26}, {f: 1.3 for f in CUT})
edit('SpEffectParam', 1260090, {'spEffectTextId_1': 1260345}, {f: round(1.1 / 1.3, 6) for f in CUT})
edit('SpEffectParam', 1260268, {'effectEndurance': 4}, {'effectEndurance': 6})
# ---------------------------------------------------------------- 守护者
CUT8 = ('slashDamageCutRate', 'blowDamageCutRate', 'thrustDamageCutRate', 'neutralDamageCutRate', 'magicDamageCutRate', 'fireDamageCutRate',
        'thunderDamageCutRate', 'darkDamageCutRate')
AIL = ('poisonDefDamageRate', 'diseaseDefDamageRate', 'bloodDefDamageRate', 'curseDefDamageRate', 'freezeDefDamageRate', 'sleepDefDamageRate',
       'madnessDefDamageRate')
# the skill's start (W_WindAttackStart, GuardianV10Event) puts 1262621 on for 10 s:
# aggro +5000 (the 15000086 field), damage taken x0.8. Synced like 15000086 (the enemies' AI runs on the host)
clone('SpEffectParam', 15000086, {'targetPriority': 500, 'stateInfo': 45043}, 1262621,
      dict({k: 0.8 for k in CUT8}, targetPriority=5000, stateInfo=0, effectEndurance=10, spEffectTextId_1=-1),
      name='夜咒 守护者树 挑衅（仇恨 +5000，受到的伤害 -20%，10 秒；15000086 副本）')
want('SpEffectParam', 1262621, '天赋树 守护者 挑衅（15000086 副本）')
# (after the copy: clones read the row as it is when the op runs) 钢铁反击 the guard aggro 15000086 (FiaV1ObserveGuard while guarding) +500 -> +1200
edit('SpEffectParam', 15000086, {'targetPriority': 500, 'stateInfo': 45043}, {'targetPriority': 1200})
# 承击 1262615: a strong (steel) guard contact (FiaV7StrongGuardContact, once per contact) adds 3 % of the ult gauge
clone('SpEffectParam', 1260209, {'ultimateArtGauge': 25}, 1262620, {'ultimateArtGauge': 3, 'effectEndurance': 0},   # pins match t4 (0.1 there)
      name='夜咒 守护者树 承击（绝招量表 +3%；1260209 副本）')
want('SpEffectParam', 1262620, '天赋树 守护者 承击 绝招量表（1260209 副本）')
# 庇护 1262617: while the steel guard is held (701530 + L1), c0000.hks fires emitter 1262622 every 0.5 s: bullet 1262622 (the ult
# aura 30901040 shape, 6 m, 0.2 s) puts 1262623 (damage taken x0.75, 1 s) on the allies round him, not on himself
clone('SpEffectParam', 701510, {'stateInfo': 629, 'defFlickPower': 70}, 1262623,
      dict({k: 0.75 for k in CUT8}, **{k: 1 for k in AIL}, stateInfo=0, defFlickPower=0, toughnessDamageCutRate=1, saReceiveDamageRate=1,
           effectEndurance=1, motionInterval=0, effectTargetSelfTarget=0, vfxId=-1, spEffectTextId_1=-1),
      name='夜咒 守护者树 庇护（周围我方受到的伤害 -25%，1 秒；701510 副本）')
want('SpEffectParam', 1262623, '天赋树 守护者 庇护 减伤（701510 副本）')
# pulses that touch allies (and himself) every 0.5 s use the blank ally hit 690000006, not the ult's aura attacks
# (700000090／700000809 count a 0-damage hit as a hit; the ult fires them once under its super armour. hit reactions and HP
# loss standing in 回春之风's field, the only guardian-line attack that hits himself). No 122
# tag, so 圣风's 技艺 → 圣 never lands on them.
clone('AtkParam_Pc', 690000006, {'subCategory1': 122}, 1262717, {'selfTarget': 1, 'subCategory1': 0},
      name='夜咒 守护者树 回春之风 回血 命中（690000006 副本，含自己）')
want('AtkParam_Pc', 1262717, '天赋树 守护者 回春之风 回血 命中（690000006 副本）')
clone('AtkParam_Pc', 690000006, {'subCategory1': 122}, 1262718, {'subCategory1': 0},
      name='夜咒 守护者树 庇护 命中（690000006 副本，只打我方）')
want('AtkParam_Pc', 1262718, '天赋树 守护者 庇护 命中（690000006 副本）')
clone('Bullet', 30901040, {'hitRadius': 15, 'spEffectId0': 701510}, 1262622,
      {'intervalCreateBulletId': -1, 'intervalCreateTimeMin': 0, 'intervalCreateTimeMax': 0, 'hitRadius': 6, 'life': 0.2, 'shootInterval': 0, 'spEffectId0': 1262623, 'spEffectId1': -1,
       'atkId_Bullet': 1262718},
      name='夜咒 守护者树 庇护 范围（30901040 副本，6 米）')
want('Bullet', 1262622, '天赋树 守护者 庇护 范围（30901040 副本）')
emitter(1262622, 1262622, '守护者树 庇护')
# 不灭之翼 (1262614, bullet 1262624, row 1262625) dropped with its node ; ids unused
# 升风 1262619 (临时气流): 大嘴's updraft 7510733 (8 m; puts 102501 on every 0.5 s, c0000.hks turns a
# jump into W_SuperJump 4) as a player bullet: 10 s, no damage (the zero root atk 1262585), its own 102501 copy 1262627 that takes on
# us only (c0000.hks reads it like 102501). The look (675195 without its lightning) comes later on an interval child: a player
# bullet may not carry a new sfx id (player-bullet sfx table) [no such table; the look is on 1262626 now, relaydirect1129]
# the zero root atk 1262585 hits enemies only (opposeTarget 1, friendly 0, self 0) and
# 1262627 skips enemies, so nobody got the jump; now 回春之风's blank ally hit 1262717 (friendly + self, no damage)
clone('SpEffectParam', 102501, {'effectEndurance': 0.5}, 1262627, {'effectTargetEnemy': 0, 'effectTargetOpposeTarget': 0},
      name='夜咒 守护者树 升风 可气流跳跃（102501 副本，只对我方）')
want('SpEffectParam', 1262627, '天赋树 守护者 升风 可气流跳跃（102501 副本）')
clone('Bullet', 7510733, {'spEffectId0': 102501, 'life': 30}, 1262626,
      {'atkId_Bullet': 1262717, 'sfxId_Bullet': -1, 'life': 16, 'spEffectId0': 1262627, 'isHitOtherBulletForceEraseA': 0},
      name='夜咒 守护者树 升风 气流（7510733 副本，16 秒）')   # updraft1123 was 10
want('Bullet', 1262626, '天赋树 守护者 升风 气流（7510733 副本）')
# the look (updraft: 675195 without its lightning = FXR 89104904 in the resident commoneffects,
# bnd/out-fx5). A new sfx id may not sit on a bullet the player-bullet sfx table counts, so the emitter fires a relay 1262659
# (0.06 s, no look) whose single interval child 1262658 carries the look for 10 s and whose end puts the updraft 1262626 down
# [relaydirect1129: no such table; the updraft carries the look, the relay has no child]
clone('Bullet', 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, 1262659,
      {'initVellocity': 0, 'maxVellocity': 0, 'minVellocity': 0, 'life': 0.06, 'hitRadius': 0, 'hitRadiusMax': 0, 'launchConditionType': 0,
       'HitBulletID': 1262626, 'intervalCreateBulletId': 1262658, 'intervalCreateTimeMin': 0.04, 'intervalCreateTimeMax': 0.04,
       'isPenetrateObj': 1, 'isPenetrateMap': 1},
      name='夜咒 守护者树 升风 中转（0.06 秒）')
want('Bullet', 1262659, '天赋树 守护者 升风 中转（30901110 副本）')
clone('Bullet', 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, 1262658,
      {'initVellocity': 0, 'maxVellocity': 0, 'minVellocity': 0, 'life': 16, 'hitRadius': 0, 'hitRadiusMax': 0, 'HitBulletID': -1,
       'sfxId_Bullet': 89104904, 'sfxPostureType': 1,
       'isPenetrateObj': 1, 'isPenetrateMap': 1}, name='夜咒 守护者树 升风 外观（89104904，16 秒）')
want('Bullet', 1262658, '天赋树 守护者 升风 外观（30901110 副本）')
emitter(1262626, 1262659, '守护者树 升风')
# ---------------------------------------------------------------- 守护者 (推风／风爆／回春之风／圣风／翼风)
# The whirlwind clips (a901 / a686 510000 charged, 510005 plain) fire their bullets by state: each clip puts 7010001 on at 0 s
# (spCategory 202, priority 10, stateInfo 2004 = the normal whirlwind) and the 长风 root 7011000 re-adds 7011001 (202, 10, 2037 =
# the 长风 whirlwind) every 0.1 s, so the newer of the two picks the events. 推风: its state picks the cloned events
# (guardian_tae.py) that throw the whirlwind at the lock target, and for a charged one c0000.hks takes 7010001／7011001 off
# and holds 长风's root copy back until the throw. 回春之风／风爆／翼风 ride their own cloned events on plain
# states kept on by c0000.hks while the node is lit; 圣风 is a skill-only (subCategory 122) physical -> holy conversion.
def g6_state(i, st, what, **over):
    clone('SpEffectParam', 9778500, {'stateInfo': 0, 'isDisableNetSync': 0}, i, dict({'stateInfo': st, 'effectEndurance': 4}, **over),
          name=f'夜咒 守护者树 {what}（状态 {st}）')
    want('SpEffectParam', i, f'天赋树 守护者 {what} 状态行（9778500 副本，stateInfo {st}）')
g6_state(1262628, 31274, '翼风')
# category 202 holds nothing off (exe 0x510bd0／0x511450: rows of 200..202 only replace a
# row of the same category AND priority; priority picks a winner only in 203 and 1000..1002), so the priority-20 rows never kept
# the vanilla throws away. Now plain node states like the others; c0000.hks takes 2004／2037 off for the charged throw instead.
g6_state(1262629, 31280, '推风 蓄力旋风')
g6_state(1262630, 31281, '推风 蓄力旋风（长风）')
# 长风's root, put on by c0000.hks (GuardianG6Keep) while the 长风 marker 1262678 is on, off while a 推风 charge is under way so
# 7011001 (2037) stops coming back: 7011000 itself as a copy that is not a relic line (no save category, no icon, no text)
clone('SpEffectParam', 7011000, {'cycleOccurrenceSpEffectId': 7011001, 'motionInterval': 0.1}, 1262679,
      {'saveCategory': -1, 'iconId': -1, 'spEffectTextId_1': -1}, name='夜咒 守护者树 长风 循环（7011000 副本）')
want('SpEffectParam', 1262679, '天赋树 守护者 长风 循环（7011000 副本，HKS 挂）')
g6_state(1262631, 31282, '回春之风 蓄力')
g6_state(1262632, 31283, '回春之风 推风')
g6_state(1262633, 31284, '回春之风 未蓄力')
g6_state(1262634, 31285, '风爆')
g6_state(1262635, 31286, '风爆（长风）')
# 回春之风: 5 % a second = 2.5 % every 0.5 s (守护之愈's 7012002 without its flat part)
clone('SpEffectParam', 7012002, {'changeHpPoint': -6}, 1262636, {'changeHpRate': -2.5, 'changeHpPoint': 0, 'spEffectTextId_1': -1},
      name='夜咒 守护者树 回春之风 回血（每次 2.5%）')
want('SpEffectParam', 1262636, '天赋树 守护者 回春之风 回血（7012002 副本）')
# 圣风: like 7120304 (the holy starting-armament relic: physical -> holy) at 100 %, only on skill attacks (subCategory 122, like
# 8972033) and in its own category so weapon buffs (category 10) stay
# no points any more (they reached the heal pulse and every 长风 tick unscaled); the damage is the weapon's holy part, see below
clone('SpEffectParam', 7120304, {'physicsAttackPower': -60, 'darkAttackPower': 66}, 1262637,
      {'physicsAttackPower': 0, 'darkAttackPower': 0, 'spAttribute': 254, 'magicSubCategoryChange1': 122, 'spCategory': 0, 'effectEndurance': 1,
       'unknown_239a': 0},
      name='夜咒 守护者树 圣风（状态行，无效果）')
want('SpEffectParam', 1262637, '天赋树 守护者 圣风 技艺转圣（7120304 副本）')
# 推风: 长风's launcher 30901110 (3 m ahead) made into a homing throw: 30 m/s for 0.4 s (12 m), turns 540 deg/s at the lock target,
# stops on the first enemy (not through characters) and puts its whirlwind there either way (launch condition 0 = always)
PUSH = {'initVellocity': 30, 'maxVellocity': 30, 'minVellocity': 30, 'life': 0.4, 'homingAngle': 540, 'shootAngleXZ': -2,
        'isPenetrateChr': 0, 'launchConditionType': 0, 'nolockTargetDist': 0}
# the throw above kept 30901110's range (dist 3 +
# gravity 999 past it), so it came down 3 m ahead like 长风's own whirlwind. Now the charged whirlwind itself travels like the
# Divine Beast Tornado (NR 210773000: 10 m/s for 5 m, then -7 m/s² down to 2): slides along the ground (FollowType 4), 12 m/s for
# 4 m then -10 m/s² down to 2 m/s, 2 s (about 12 m), turns 60°/s at the lock target, goes through enemies and hits each once with
# the charged whirlwind's attack; its look is 900009 plus a 900009 pulse every 0.5 s that carries on at its speed (30901114 copy).
# With 长风 the 7 s whirlwind stays where it stops. The rows keep their ids (and reservations); 风爆／回春之风 follow MOTION too.
# homingAngleX 0 = no pitch homing. With 1125's hormingStopRange 0 the
# 60 deg/s homing kept pitching at the lock point once under it, so the tornado and 风爆's launchers flew up (风爆 burst in the air).

# pushfloor1129
# the cause was the start: the throws left from 长风's throw point, dummy 130, which sits on the left weapon (c0000.flver attach
# L_Weapon), so the tornado started at the weapon's height and in the weapon's direction. tree/guardian_tae.py pushfloor1129 moves
# the throws on this path to 270 (the plain charged whirlwind's point, on the ground 1.4 m ahead, facing forward). Gravity 0 -> 100
# stays: FollowType 4 does not pull a bullet down by itself, and native ground waves on FollowType 4 carry it (enemy wave
# 4900730／4900738: 100, 30 m/s for 2 s), so the tornado follows the ground and a lock aimed up at a tall target comes back down.
# The pulses (PULSE_MOVE) take the same gravity; 风爆／回春之风's launchers follow MOTION. Not from relaydirect1129: the plain tornado

# [pushowner1129 below: 270 throws backwards and the lock aim lifts it; the direction now comes from the guardian, lock aim off;
#  pushstraight1129: no homing either; pushbeast1130: no ground slide, the Divine Beast Tornado's flight through the map, no gravity]
MOTION = {'life': 2, 'dist': 4, 'initVellocity': 12, 'maxVellocity': 12, 'minVellocity': 2, 'accelInRange': 0, 'accelOutRange': -10,
          'gravityInRange': 100, 'gravityOutRange': 100, 'homingAngle': 60, 'homingAngleX': 0, 'hormingStopRange': 0, 'lockShootLimitAng': 60, 'FollowType': 4,
          'followOffset_BaseHeight': 0, 'shootAngleXZ': 0, 'isPenetrateChr': 1, 'isPenetrateMap': 0, 'launchConditionType': 0,
          'nolockTargetDist': 0}
PULSE_MOVE = {'FollowType': 4, 'initVellocity': 0, 'maxVellocity': 12, 'minVellocity': 0, 'accelInRange': -10, 'accelOutRange': -10,
              'dist': 0, 'isPenetrateMap': 0, 'gravityInRange': 100, 'gravityOutRange': 100}
TORNADO_PULSE = {'intervalCreateBulletId': 1262706, 'intervalCreateTimeMin': 0.5, 'intervalCreateTimeMax': 0.5, 'isInheritSpeedToChild': 1}
clone('Bullet', 30901114, {'sfxId_Bullet': 900009, 'life': 0.35}, 1262706, PULSE_MOVE, name='夜咒 守护者树 推风 龙卷风 脉冲（30901114 副本，随行）')
want('Bullet', 1262706, '天赋树 守护者 推风 龙卷风 脉冲（30901114 副本）')
# A clone's source has to be a row of the input (t4), so the 暴风 versions are the vanilla rows with 暴风's fields written out
# (G_BUL: 1262541／1262543／1262545／1262547 differ from their sources only here)
STORM = {30901001: {'atkId_Bullet': 1262540, 'hitRadius': 5, 'hitRadiusMax': 5, 'spEffectIDForShooter': 1262558},
         30901006: {'atkId_Bullet': 1262541, 'hitRadius': 4, 'hitRadiusMax': 4, 'spEffectIDForShooter': 1262559},
         30901111: {'spEffectIDForShooter': 1262558}, 30901116: {'spEffectIDForShooter': 1262559}}
# the plain versions as the restored vanilla rows (回原版 above): t4 still has FIA's fixed radius and its 15000024／15000023
# shooter effects (烈风's stamina drain／回风's refill), which the copies had carried along
PLAIN = {30901001: {'hitRadius': 0.1, 'hitRadiusMax': 4.5, 'spEffectIDForShooter': 0},
         30901006: {'hitRadius': 0.1, 'hitRadiusMax': 3.5, 'spEffectIDForShooter': 0},
         30901111: {'spEffectIDForShooter': 0}, 30901116: {'spEffectIDForShooter': 0}}
G6_PUSH =[(1262640, False, -1, '推风'), (1262641, False, 30901111, '推风（长风）'), (1262642, True, -1, '推风（暴风）'),
           (1262643, True, 1262545, '推风（暴风、长风）')]
for i, storm, hit, what in G6_PUSH:
    clone('Bullet', 30901001, {'sfxId_Bullet': 900009, 'life': 1}, i,
          dict(MOTION, **(STORM if storm else PLAIN)[30901001], HitBulletID=hit, **TORNADO_PULSE),
          name=f'夜咒 守护者树 {what} 龙卷风（30901001 副本{f" → {hit}" if hit > 0 else ""}）')
    want('Bullet', i, f'天赋树 守护者 {what} 推出（30901110 副本）')   # reserved with this text
# 回春之风: launchers on 长风's paths (charged 30901110, plain 30901115) and on 推风's -> a field without damage that heals the allies
# in it every 0.5 s (守护之愈's heal pulse 30901188 at 5 m, no look; the healed get 7012002's glow)
clone('Bullet', 30901188, {'spEffectId0': 7012002, 'hitRadius': 15}, 1262649,
      {'hitRadius': 5, 'hitRadiusMax': 5, 'shootInterval': 0, 'sfxId_Bullet': -1, 'spEffectId0': 1262636, 'atkId_Bullet': 1262717},
      name='夜咒 守护者树 回春之风 回血（5 米）')
want('Bullet', 1262649, '天赋树 守护者 回春之风 回血（30901188 副本）')
for i, src, pins, life, what in ((1262647, 30901111, {'atkId_Bullet': 600000082}, 7, '回春之风 旋风区（7 秒）'),
                                 (1262648, 30901116, {'atkId_Bullet': 600000083}, 4, '回春之风 旋风区（4 秒）')):
    clone('Bullet', src, pins, i, {'atkId_Bullet': 690000001, 'sfxId_Bullet': -1, 'life': life, 'intervalCreateBulletId': 1262649,
                                   'spEffectIDForShooter': -1, 'isUseSharedHitList': 0}, name=f'夜咒 守护者树 {what}')
    want('Bullet', i, f'天赋树 守护者 {what}（{src} 副本）')
for i, src, pins, over, what in ((1262644, 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, {'HitBulletID': 1262647}, '回春之风 蓄力'),
                                 (1262645, 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, dict(MOTION, HitBulletID=1262647), '回春之风 推风'),
                                 (1262646, 30901115, {'HitBulletID': 30901116, 'initVellocity': 50}, {'HitBulletID': 1262648}, '回春之风 未蓄力')):
    clone('Bullet', src, pins, i, over, name=f'夜咒 守护者树 {what} 发射（{src} 副本）')
    want('Bullet', i, f'天赋树 守护者 {what} 发射（{src} 副本）')
# 风爆: a second throw on 推风's path -> an unseen timer as long as the whirlwind (1 s, 长风 7 s) -> the blast (weapon 100 %, 5 m,
# EXLARGE knock-back, the steel guard counter's shockwave look 900019)
clone('AtkParam_Pc', 600000050, {'subCategory1': 122}, 1262655,
      {'atkPhysCorrection': 100, 'atkMagCorrection': 100, 'atkFireCorrection': 100, 'atkThunCorrection': 100, 'atkDarkCorrection': 0,
       'dmgLevel': 4, 'knockbackDist': 3}, name='夜咒 守护者树 风爆（武器 100%，吹倒）')
want('AtkParam_Pc', 1262655, '天赋树 守护者 风爆（600000050 副本）')
# the blast loses 900019; the timer ends in a

# and whose end puts the blast down. A new sfx id may not sit on the counted chain (BPC -> HitBulletID), interval children are free.
# [relaydirect1129: no such table; the blast carries the look, the relay has no child]
clone('Bullet', 30901001, {'atkId_Bullet': 600000050}, 1262654,
      {'atkId_Bullet': 1262655, 'sfxId_Bullet': -1, 'life': 0.3, 'hitRadius': 5, 'hitRadiusMax': 5, 'spreadTime': 0, 'spEffectId0': -1, 'spEffectIDForShooter': -1},
      name='夜咒 守护者树 风爆 爆开（5 米）')
want('Bullet', 1262654, '天赋树 守护者 风爆 爆开（30901001 副本）')
clone('Bullet', 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, 1262680,
      {'initVellocity': 0, 'maxVellocity': 0, 'minVellocity': 0, 'life': 0.06, 'hitRadius': 0, 'hitRadiusMax': 0, 'launchConditionType': 0,
       'HitBulletID': 1262654, 'intervalCreateBulletId': 1262681, 'intervalCreateTimeMin': 0.04, 'intervalCreateTimeMax': 0.04,
       'isPenetrateObj': 1, 'isPenetrateMap': 1}, name='夜咒 守护者树 风爆 中转（0.06 秒）')
want('Bullet', 1262680, '天赋树 守护者 风爆 中转（30901110 副本）')
clone('Bullet', 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, 1262681,
      {'initVellocity': 0, 'maxVellocity': 0, 'minVellocity': 0, 'life': 1.5, 'hitRadius': 0, 'hitRadiusMax': 0, 'HitBulletID': -1,
       'sfxId_Bullet': 89104907, 'sfxPostureType': 1, 'isPenetrateObj': 1, 'isPenetrateMap': 1}, name='夜咒 守护者树 风爆 外观（89104907，1.5 秒）')
want('Bullet', 1262681, '天赋树 守护者 风爆 外观（30901110 副本）')
# the launchers travel with the tornado (MOTION, 2 s) and the timer only waits for 长风's 7 s whirlwind (0.05 s without)
for i, t, life, what in ((1262650, 1262652, 0.05, '风爆'), (1262651, 1262653, 7, '风爆（长风）')):
    clone('Bullet', 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, i, dict(MOTION, HitBulletID=t), name=f'夜咒 守护者树 {what} 推出')
    want('Bullet', i, f'天赋树 守护者 {what} 推出（30901110 副本）')
    clone('Bullet', 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, t,
          {'initVellocity': 0, 'maxVellocity': 0, 'minVellocity': 0, 'life': life, 'launchConditionType': 0, 'HitBulletID': 1262680,
           'hitRadius': 0, 'hitRadiusMax': 0, 'isPenetrateMap': 1, 'isPenetrateObj': 1},
          name=f'夜咒 守护者树 {what} 计时（{life} 秒）')   # via the look relay; 1125: passes ground/objects, else 长风 bursts at once
    want('Bullet', t, f'天赋树 守护者 {what} 计时（30901110 副本）')
# the private judges (guardian_tae.py): 6970..6973 推风, 6974..6976 回春之风, 6977／6978 风爆; 7207 翼风 = 风之领域's whirlwind
# 1262550 (weapon 80 %, 5 m, pulls) at the ult's landing (a686 610010)
G6_BPC = {600000970: 1262640, 600000971: 1262641, 600000972: 1262642, 600000973: 1262643, 600000974: 1262644, 600000975: 1262645,
          600000976: 1262646, 600000977: 1262650, 600000978: 1262651}
for i, ref in G6_BPC.items():
    clone('BehaviorParam_PC', 600000084, {'refType': 1, 'refId': 30901110}, i, {'refId': ref, 'behaviorJudgeId': i % 1000},
          name=f'夜咒 守护者树 g6 判定 {6000 + i % 1000}（600000084 副本）')
    want('BehaviorParam_PC', i, f'天赋树 守护者 g6 私有判定 {6000 + i % 1000}（600000084 副本 → 子弹 {ref}）')
clone('BehaviorParam_PC', 700000090, {'refType': 1, 'refId': 30901040}, 700000207, {'refId': 1262550, 'behaviorJudgeId': 207},
      name='夜咒 守护者树 翼风 判定 7207（700000090 副本）')
want('BehaviorParam_PC', 700000207, '天赋树 守护者 翼风 私有判定 7207（700000090 副本，落地用）')
# 展翼救援 (1262656／1262657) dropped with its node ; the ids stay unused
# the 长风 extension hits (every 0.5 s, shared by the relic
# 7011000 and the tree node) back to vanilla NR 15 % of the skill weapon; the combined values were 45 % charged / 20 % plain.
# Range and the plain one's pull (knockbackDist -2) stay.
edit('AtkParam_Pc', 600000082, {'atkPhysCorrection': 45}, dict({k: 15 for k in COR}, atkDarkCorrection=0, **GALE_TAG, **GALE_FULL_BUFF))
edit('AtkParam_Pc', 600000083, {'atkPhysCorrection': 20}, dict({k: 15 for k in COR}, atkDarkCorrection=0, **GALE_FULL_BUFF))

# 圣风's flat points (1262637: physical -100, holy +100 on skill attacks) reached every hit that touches him, the 0-correction
# heal pulse included, and put 100 holy unscaled on each 长风 tick. Now the skill weapon 60100000 has holy 150 beside its
# physical 150 (reinforce 8000 scales both alike, no stat scaling), every guardian skill row leaves it out (atkDarkCorrection 0
# above: 600000050／55／82／83, 1262540／41, 风爆 1262655; the heal and the relic rows 600000070／71 have no corrections), and
# 圣风's own whirlwinds (G9_HIT) hit with copies that take only the holy part. 1262637 stays as the held state, without points.
edit('EquipParamWeapon', 60100000, {'attackBasePhysics': 150, 'attackBaseDark': 0}, {'attackBaseDark': 150})
# (a clone reads the input row, t4: FIA's corrections and knock-back there, so all of them are written out)
T4_PIN = {600000050: {'atkPhysCorrection': 280, 'knockbackDist': -6}, 600000055: {'atkPhysCorrection': 135, 'knockbackDist': -6},
          600000082: {'atkPhysCorrection': 45}, 600000083: {'atkPhysCorrection': 20}}
for hid, src, mv, extra, what in ((1262719, 600000050, 100, dict(knockbackDist=-4.5, **GALE_TAG), '蓄力'), (1262720, 600000055, 100, {'knockbackDist': -4.5}, '未蓄力'),
                                  (1262721, 600000082, 15, dict(GALE_TAG, **GALE_FULL_BUFF), '长风 蓄力'), (1262722, 600000083, 15, GALE_FULL_BUFF, '长风 未蓄力'),
                                  (1262723, 600000050, 135, dict(knockbackDist=-6, **GALE_TAG), '蓄力（暴风）'),
                                  (1262724, 600000055, 135, {'knockbackDist': -6}, '未蓄力（暴风）')):
    clone('AtkParam_Pc', src, T4_PIN[src], hid,
          dict({k: mv for k in COR}, atkPhysCorrection=0, **extra), name=f'夜咒 守护者树 圣风 {what}（{src} 副本，只吃圣）')
    want('AtkParam_Pc', hid, f'天赋树 守护者 圣风 {what} 伤害（{src} 副本）')
HOLY_ATK = {600000050: 1262719, 600000055: 1262720, 600000082: 1262721, 600000083: 1262722, 1262540: 1262723, 1262541: 1262724}


# one's 900010 (bnd/out-fx6 commoneffects). Beside each skill whirlwind the clip throws a look-only twin on the same path
# (guardian_tae.py , judges 6920..6925, on the four states c0000.hks GuardianG6Keep holds by what is lit). A new sfx id may not sit
# on a bullet the player-bullet sfx table counts (BPC-referenced and their HitBulletID chain), so the twin launcher ends in a relay
# (0.06 s) whose one interval child (0.04 s in) carries the look as long as the whirlwind still lives.
# [relaydirect1129: no such table; the relays hand the look on at their end]
g6_state(1262660, 31287, '圣风 外观')
g6_state(1262661, 31288, '圣风 外观（长风）')
g6_state(1262662, 31289, '圣风 外观（推风）')
g6_state(1262663, 31290, '圣风 外观（推风、长风）')
G7_LOOK = [(1262664, 1262668, 89104905, 0.96, '蓄力 1 秒'), (1262665, 1262669, 89104905, 6.96, '蓄力 7 秒'),
           (1262666, 1262670, 89104906, 0.96, '未蓄力 1 秒'), (1262667, 1262671, 89104906, 3.96, '未蓄力 4 秒')]
for look, relay, sfx, life, what in G7_LOOK:
    clone('Bullet', 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, look,
          {'initVellocity': 0, 'maxVellocity': 0, 'minVellocity': 0, 'life': life, 'hitRadius': 0, 'hitRadiusMax': 0, 'HitBulletID': -1,
           'sfxId_Bullet': sfx, 'sfxPostureType': 1, 'isPenetrateObj': 1, 'isPenetrateMap': 1}, name=f'夜咒 守护者树 圣风 外观 {what}（{sfx}）')
    want('Bullet', look, f'天赋树 守护者 圣风 外观 {what}（30901110 副本）')
    clone('Bullet', 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, relay,
          {'initVellocity': 0, 'maxVellocity': 0, 'minVellocity': 0, 'life': 0.06, 'hitRadius': 0, 'hitRadiusMax': 0, 'launchConditionType': 0,
           'HitBulletID': -1, 'intervalCreateBulletId': look, 'intervalCreateTimeMin': 0.04, 'intervalCreateTimeMax': 0.04,
           'isPenetrateObj': 1, 'isPenetrateMap': 1}, name=f'夜咒 守护者树 圣风 外观 {what} 中转')
    want('Bullet', relay, f'天赋树 守护者 圣风 外观 {what} 中转（30901110 副本）')
# the twin launchers copy the whirlwind's own (30901000 / 30901005 at dummy 270, 30901110 / 30901115 3 m ahead, 推风's PUSH throw)
G7_THROW = [(1262672, 30901000, {'HitBulletID': 30901001}, {}, 1262668, '蓄力'),
            (1262673, 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, {}, 1262669, '蓄力（长风）'),
            (1262674, 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, PUSH, 1262668, '蓄力（推风）'),
            (1262675, 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, PUSH, 1262669, '蓄力（推风、长风）'),
            (1262676, 30901005, {'HitBulletID': 30901006}, {}, 1262670, '未蓄力'),
            (1262677, 30901115, {'HitBulletID': 30901116, 'initVellocity': 50}, {}, 1262671, '未蓄力（长风）')]
for i, src, pins, over, relay, what in G7_THROW:
    clone('Bullet', src, pins, i, dict(over, HitBulletID=relay), name=f'夜咒 守护者树 圣风 外观 {what} 发射（{src} 副本）')
    want('Bullet', i, f'天赋树 守护者 圣风 外观 {what} 发射（{src} 副本）')
G7_BPC = {600000920: 1262672, 600000921: 1262673, 600000922: 1262674, 600000923: 1262675, 600000924: 1262676, 600000925: 1262677}
for i, ref in G7_BPC.items():
    clone('BehaviorParam_PC', 600000084, {'refType': 1, 'refId': 30901110}, i, {'refId': ref, 'behaviorJudgeId': i % 1000},
          name=f'夜咒 守护者树 圣风 外观 判定 {6000 + i % 1000}（600000084 副本）')
    want('BehaviorParam_PC', i, f'天赋树 守护者 圣风 外观 私有判定 {6000 + i % 1000}（600000084 副本 → 子弹 {ref}）')
# ---------------------------------------------------------------- 守护者 圣风 染色

# bnd/out-fx9). While 圣风 is lit c0000.hks keeps 7010001／7011001 (2004／2037) off, so the clip's own throws stay quiet, and the
# states (31287 plain, 31288 长风, 31289 推风, 31290 推风＋长风; guardian_tae.py events 6979..6990)
# throw copies of the same bullets with no look of their own (sfx -1). The gold look rides interval children (not on the
# player-bullet sfx table's chain): a launcher／relay child at 0.04 s for the first second, the 长风 pulses (30901114／30901119
# copies) and the tornado's moving pulses after that. 暴风 (a686) has its own judges and bullets.
# [relaydirect1129: no such table; the gold look sits on the whirlwinds themselves, launchers／relays have no child]
# every clone below reads a vanilla row of the input (t4); 暴风's versions write STORM's fields out
LOOK_STILL = {'initVellocity': 0, 'maxVellocity': 0, 'minVellocity': 0, 'hitRadius': 0, 'hitRadiusMax': 0, 'HitBulletID': -1,
              'sfxPostureType': 1, 'isPenetrateObj': 1, 'isPenetrateMap': 1}
for i, sfx, what in ((1262682, 89104909, '蓄力'), (1262683, 89104910, '未蓄力')):
    clone('Bullet', 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, i, dict(LOOK_STILL, life=0.96, sfxId_Bullet=sfx),
          name=f'夜咒 守护者树 圣风 金色旋风 {what}（{sfx}）')
    want('Bullet', i, f'天赋树 守护者 圣风 金色旋风 {what}（30901110 副本）')
for i, src, old, sfx, what in ((1262684, 30901114, 900009, 89104909, '蓄力'), (1262685, 30901119, 900010, 89104910, '未蓄力')):
    clone('Bullet', src, {'sfxId_Bullet': old, 'life': 0.35}, i, {'sfxId_Bullet': sfx}, name=f'夜咒 守护者树 圣风 金色脉冲 {what}（{src} 副本）')
    want('Bullet', i, f'天赋树 守护者 圣风 金色脉冲 {what}（{src} 副本）')
clone('Bullet', 30901114, {'sfxId_Bullet': 900009, 'life': 0.35}, 1262707, dict(PULSE_MOVE, sfxId_Bullet=89104909),
      name='夜咒 守护者树 圣风 推风 金色脉冲（30901114 副本，随行）')
want('Bullet', 1262707, '天赋树 守护者 圣风 推风 金色脉冲（30901114 副本）')
clone('Bullet', 30901114, {'sfxId_Bullet': 900009, 'life': 0.35}, 1262708,
      dict({k: MOTION[k] for k in ('dist', 'initVellocity', 'maxVellocity', 'minVellocity', 'accelInRange', 'accelOutRange', 'homingAngle', 'homingAngleX',
                                   'hormingStopRange', 'lockShootLimitAng', 'FollowType', 'followOffset_BaseHeight', 'shootAngleXZ',
                                   'isPenetrateMap')}, sfxId_Bullet=89104909, life=0.5),
      name='夜咒 守护者树 圣风 推风 金色起手（随行 0.5 秒）')
want('Bullet', 1262708, '天赋树 守护者 圣风 推风 金色起手（30901114 副本）')
# the whirlwinds without their look (damage, pull, 暴风's shooter signals as the originals); (id, source, storm, extra, what)
G9_HIT = [(1262686, 30901001, False, {}, '蓄力'), (1262687, 30901001, True, {}, '蓄力（暴风）'),
          (1262688, 30901006, False, {}, '未蓄力'), (1262689, 30901006, True, {}, '未蓄力（暴风）'),
          (1262690, 30901111, False, {'intervalCreateBulletId': 1262684}, '蓄力（长风）'),
          (1262691, 30901111, True, {'intervalCreateBulletId': 1262684}, '蓄力（暴风、长风）'),
          (1262692, 30901116, False, {'intervalCreateBulletId': 1262685}, '未蓄力（长风）'),
          (1262693, 30901116, True, {'intervalCreateBulletId': 1262685}, '未蓄力（暴风、长风）'),
          (1262709, 30901001, False, dict(MOTION, HitBulletID=-1, **dict(TORNADO_PULSE, intervalCreateBulletId=1262707)), '推风'),
          (1262710, 30901001, False, dict(MOTION, HitBulletID=1262698, **dict(TORNADO_PULSE, intervalCreateBulletId=1262707)), '推风（长风）'),
          (1262711, 30901001, True, dict(MOTION, HitBulletID=-1, **dict(TORNADO_PULSE, intervalCreateBulletId=1262707)), '推风（暴风）'),
          (1262712, 30901001, True, dict(MOTION, HitBulletID=1262699, **dict(TORNADO_PULSE, intervalCreateBulletId=1262707)), '推风（暴风、长风）')]
SFX_OF = {30901001: 900009, 30901006: 900010, 30901111: 900009, 30901116: 900010}
BASE_ATK = {30901001: 600000050, 30901006: 600000055, 30901111: 600000082, 30901116: 600000083}
for i, src, storm, extra, what in G9_HIT:
    over = dict((STORM if storm else PLAIN)[src], **extra, sfxId_Bullet=-1)
    over['atkId_Bullet'] = HOLY_ATK[over.get('atkId_Bullet', BASE_ATK[src])]   # only the weapon's holy part
    clone('Bullet', src, {'sfxId_Bullet': SFX_OF[src]}, i, over, name=f'夜咒 守护者树 圣风 {what} 旋风（{src} 副本，无外观）')
    want('Bullet', i, f'天赋树 守护者 圣风 {what} 旋风（{src} 副本）')
# launchers: the main whirlwinds' (0.05 s, look child at 0.04 s) and the tornado's (same, then the tornado)
G9_LAUNCH = [(1262694, 30901000, {'HitBulletID': 30901001}, 1262686, 1262682, '蓄力'),
             (1262695, 30901000, {'HitBulletID': 30901001}, 1262687, 1262682, '蓄力（暴风）'),
             (1262696, 30901005, {'HitBulletID': 30901006}, 1262688, 1262683, '未蓄力'),
             (1262697, 30901005, {'HitBulletID': 30901006}, 1262689, 1262683, '未蓄力（暴风）'),
             (1262713, 30901000, {'HitBulletID': 30901001}, 1262709, 1262708, '推风'),
             (1262714, 30901000, {'HitBulletID': 30901001}, 1262710, 1262708, '推风（长风）'),
             (1262715, 30901000, {'HitBulletID': 30901001}, 1262711, 1262708, '推风（暴风）'),
             (1262716, 30901000, {'HitBulletID': 30901001}, 1262712, 1262708, '推风（暴风、长风）')]
for i, src, pins, hit, look, what in G9_LAUNCH:
    clone('Bullet', src, pins, i, {'HitBulletID': hit, 'intervalCreateBulletId': look, 'intervalCreateTimeMin': 0.04, 'intervalCreateTimeMax': 0.04},
          name=f'夜咒 守护者树 圣风 {what} 发射（{src} 副本）')
    want('Bullet', i, f'天赋树 守护者 圣风 {what} 发射（{src} 副本）')
# 长风: the 3 m throw lands on a relay (0.06 s, look child at 0.04 s) that puts the 7 s／4 s whirlwind down
for i, hit, look, what in ((1262698, 1262690, 1262682, '蓄力（长风）'), (1262699, 1262691, 1262682, '蓄力（暴风、长风）'),
                           (1262700, 1262692, 1262683, '未蓄力（长风）'), (1262701, 1262693, 1262683, '未蓄力（暴风、长风）')):
    clone('Bullet', 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, i,
          {'initVellocity': 0, 'maxVellocity': 0, 'minVellocity': 0, 'life': 0.06, 'hitRadius': 0, 'hitRadiusMax': 0, 'launchConditionType': 0,
           'HitBulletID': hit, 'intervalCreateBulletId': look, 'intervalCreateTimeMin': 0.04, 'intervalCreateTimeMax': 0.04,
           'isPenetrateObj': 1, 'isPenetrateMap': 1}, name=f'夜咒 守护者树 圣风 {what} 中转')
    want('Bullet', i, f'天赋树 守护者 圣风 {what} 中转（30901110 副本）')
for i, src, pins, relay, what in ((1262702, 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, 1262698, '蓄力（长风）'),
                                  (1262703, 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, 1262699, '蓄力（暴风、长风）'),
                                  (1262704, 30901115, {'HitBulletID': 30901116, 'initVellocity': 50}, 1262700, '未蓄力（长风）'),
                                  (1262705, 30901115, {'HitBulletID': 30901116, 'initVellocity': 50}, 1262701, '未蓄力（暴风、长风）')):
    clone('Bullet', src, pins, i, {'HitBulletID': relay}, name=f'夜咒 守护者树 圣风 {what} 发射（{src} 副本）')
    want('Bullet', i, f'天赋树 守护者 圣风 {what} 发射（{src} 副本）')
# judges (guardian_tae.py): a901 6979 蓄力, 6980 长风, 6981 推风, 6982 推风＋长风, 6983 未蓄力, 6984 未蓄力＋长风; a686 (暴风) 6985..6990
G9_BPC = {600000979: 1262694, 600000980: 1262702, 600000981: 1262713, 600000982: 1262714, 600000983: 1262696, 600000984: 1262704,
          600000985: 1262695, 600000986: 1262703, 600000987: 1262715, 600000988: 1262716, 600000989: 1262697, 600000990: 1262705}
for i, ref in G9_BPC.items():
    clone('BehaviorParam_PC', 600000084, {'refType': 1, 'refId': 30901110}, i, {'refId': ref, 'behaviorJudgeId': i % 1000},
          name=f'夜咒 守护者树 圣风 判定 {6000 + i % 1000}（600000084 副本）')
    want('BehaviorParam_PC', i, f'天赋树 守护者 圣风 私有判定 {6000 + i % 1000}（600000084 副本 → 子弹 {ref}）')
# ---------------------------------------------------------------- EquipParamWeapon copies
for c in COPIES:
    cid, src = c['id'], c['source']
    assert not any(cid <= i < cid + 10000 for i in WEP), cid
    w = WEP[src]
    # 仕女剑 67500000 (轻大剑) is rarity 1; its copy is 0 like the others (武器附加's grade payloads, the grey frame)
    assert w['isHeroPointCorrect'] == 0 and (w['rarity'] == 0 or src == 67500000), src
    origin = {k: cid for k in ('originEquipWep',) + tuple(f'originEquipWep{i}' for i in range(1, 26)) if k in w}
    over = dict(origin)
    if w['rarity']:   # + NR's 必需等级 (throwAtkRate) of a white one, 1 (it kept 仕女剑's 3)
        over['rarity'], over['throwAtkRate'] = 0, 1
        # the rest of NR's white tier too: reinforce / smithing set 0 (blue 200 / 100), and


        over['reinforceTypeId'], over['materialSetId'] = 0, 0
        over.update({k: round(w[k] * 0.75) for k in ('attackBasePhysics', 'attackBaseMagic', 'attackBaseFire', 'attackBaseThunder',
                                                     'attackBaseDark') if w[k]})
    if c['hero']:
        over['isHeroPointCorrect'] = 1
    over.update(c.get('set', {}))   # sun1123: 太阳纹盾 12880000 = ERTE 太阳纹盾 model 8285, 无战技, icon 45255 (trees.py)
    clone('EquipParamWeapon', src, {'isHeroPointCorrect': 0}, cid, over,
          name=f'{c["name"]}（{src} 副本{" + 英雄武器标记" if c["hero"] else ""}，天赋树 出击「{c["opt"]}」）')
    want('EquipParamWeapon', cid, f'天赋树 出击武器「{c["opt"]}」（{src} 副本）')


edit('EquipParamWeapon', 12610000, {'equipModelId': 200, 'swordArtsParamId': 115, 'isHeroPointCorrect': 1},
     {'equipModelId': 8161, 'swordArtsParamId': 603, 'iconId': 45131}, name='渡夜者的太阳直剑（2000000 副本 + 英雄武器标记，ERTE 太阳直剑模型 8161／图标 45131、黄金树立誓，天赋树 初始武器「直剑」）')

# ---------------------------------------------------------------- 烈风: the charged chains' blank bullets carry 246
clone('AtkParam_Pc', 690000001, {'subCategory1': 122, 'atkPhysCorrection': 0}, GALE_ROOT_ATK, dict(GALE_TAG),
      name='夜咒 守护者树 蓄力旋风 空根（690000001 副本＋246）')
want('AtkParam_Pc', GALE_ROOT_ATK, '天赋树 守护者 蓄力旋风 空根攻击（690000001 副本，带 246）')

# above an untagged hit or reached by any other behaviour (风爆's and the uncharged chains' stay on 690000001)
GALE_ROOTS = (30901000, 30901110, 1262540, 1262544, 1262694, 1262695, 1262698, 1262699, 1262702, 1262703, 1262713, 1262714,
              1262715, 1262716)
for b in GALE_ROOTS:
    made = [op for op in ops if op['type'] == 'cloneMatchingRow' and op['targetParam'] == 'Bullet' and op['targetRowId'] == b]
    for op in made:
        op['fieldOverrides'] = dict(op['fieldOverrides'], atkId_Bullet=GALE_ROOT_ATK)   # copy: override dicts are shared
    if not made:
        edit('Bullet', b, {'atkId_Bullet': 690000001}, {'atkId_Bullet': GALE_ROOT_ATK})
# galeonce1123 with 长风 the tornado 1262643／1262712 (marker 1262558
# at the throw) ends in 长风's 7 s whirlwind 1262545／1262691 (via relay 1262699), which carried 1262558 too, so 烈风 drained again 2 s
# later. The marker moves off those whirlwinds onto 长风's own launchers 1262544／1262703 (thrown at the same moment): every charged

GALE_ONCE = {1262544: 1262558, 1262703: 1262558, 1262545: 0, 1262691: 0}
for b, v in GALE_ONCE.items():
    made = [op for op in ops if op['type'] == 'cloneMatchingRow' and op['targetParam'] == 'Bullet' and op['targetRowId'] == b]
    assert len(made) == 1, b
    made[0]['fieldOverrides'] = dict(made[0]['fieldOverrides'], spEffectIDForShooter=v)   # copy: STORM's dicts are shared
# pushlong1128 with 长风 the tornado itself carried the
# charged main hit (600000050／1262540, holy 1262719／1262723) on the way and 长风's 7 s whirlwind at the end, one main hit more than
# 长风 without 推风 (vanilla 长风 throws a blank 30901110 -> only the 0.5 s ticks). Those four tornadoes now hit with 长风's blank root
# (GALE_ROOT_ATK: tag 246, byRate／byDmg 100, so the ticks still take 烈风／孤注) and drop the charged hit effect 701520 like 30901110.

for b in (1262641, 1262643, 1262710, 1262712):
    made = [op for op in ops if op['type'] == 'cloneMatchingRow' and op['targetParam'] == 'Bullet' and op['targetRowId'] == b]
    assert len(made) == 1, b
    made[0]['fieldOverrides'] = dict(made[0]['fieldOverrides'], atkId_Bullet=GALE_ROOT_ATK, spEffectId0=0)
# glintself1129 the skill-hit cards' listeners
# (stateInfo 152, tag 122) put their payload on whoever the hit lands on (native collector 0x43C7EC..0x43C8ED has no friend/foe
# check). 回春之风's heal pulse 1262649 and 升风's updraft 1262626 hit the player and allies under blank ancestors on 690000001
# (tag 122), so they counted as skill hits. Those ancestors now use vanilla's untagged blank atk 1.

for b in (1262644, 1262645, 1262646, 1262647, 1262648, 1262659):
    made = [op for op in ops if op['type'] == 'cloneMatchingRow' and op['targetParam'] == 'Bullet' and op['targetRowId'] == b]
    assert len(made) == 1, b
    made[0]['fieldOverrides'] = dict(made[0]['fieldOverrides'], atkId_Bullet=1)


# child at 0.04) only appeared when one frame's elapsed time fell in [0.04, life), a 0.01／0.02 s window: at 30 fps nearly never

# (sfxId_Bullet, the way vanilla 30901001／30901111 carry 900009 and 7510733 carries 675195); the relays keep their life and
# HitBulletID (same timing) without the interval child. The look-only rows 1262658／1262681／1262682／1262683／1262708 are unused.

# the previous relays are unreachable  (judges 6920..6925 gone); they hand the look on at their end instead.

NO_IVL = {'intervalCreateBulletId': -1, 'intervalCreateTimeMin': 0, 'intervalCreateTimeMax': 0}
RELAY_DIRECT = {1262626: {'sfxId_Bullet': 89104904}, 1262659: NO_IVL,   # 升风: the updraft (was relay 1262659's child 1262658)
                1262654: {'sfxId_Bullet': 89104907}, 1262680: NO_IVL}   # 风爆: the blast (was relay 1262680's child 1262681)
RELAY_DIRECT.update({relay: dict(NO_IVL, HitBulletID=look) for look, relay, sfx, life, what in G7_LOOK})
RELAY_DIRECT.update({i: {'sfxId_Bullet': {30901001: 89104909, 30901111: 89104909, 30901006: 89104910, 30901116: 89104910}[src]}
                     for i, src, storm, extra, what in G9_HIT})   # 圣风 whirlwinds, tornadoes included
RELAY_DIRECT.update({i: NO_IVL for i in [r[0] for r in G9_LAUNCH] + [1262698, 1262699, 1262700, 1262701]})
for b, over in RELAY_DIRECT.items():
    made = [op for op in ops if op['type'] == 'cloneMatchingRow' and op['targetParam'] == 'Bullet' and op['targetRowId'] == b]
    assert len(made) == 1, b
    made[0]['fieldOverrides'] = dict(made[0]['fieldOverrides'], **over)
# pushowner1129
# a bullet the judge throws straight from a dummy leaves in the dummy's direction, and from 270 that is backwards (vanilla's
# 30901001 sits still there, so it never showed). With a lock, lockShootLimitAng 60 aimed the throw at the target's lock point,
# pitch included, so the tornado rose to the enemy's head. 风爆's launchers share the motion, so they burst behind or in the air.
# Now like the vanilla charged whirlwind (30901000, 0.05 s -> 30901001): the seven rows the judges threw directly sit behind a
# 0.05 s launcher (30901000 copies 1262860..1262866, the BPC rows point at them), and every MOTION row is a child that takes the
# guardian's facing as its base (isOwnerOverrideInitAngle 1: level, forward) without the lock aim (lockShootLimitAng 0); the
# homing was kept here (wrongly taken as level-only, see pushstraight1129 below). The 圣风 tornadoes already sat behind
# 1262713..1262716. Each launcher hits with the blank root its chain had: 246 for the tornadoes (烈风, like 30901000), 1 for

# (same rows; the seven ids were reserved there).
# pushstraight1129 NR's in-flight homing
# (0x14034d290) turns the direction toward lock point + targetYOffsetRange about cross(dir, to-target), pitch included; nothing
# in the bullet code reads homingAngleX, so 0 there does not keep it level. Locked, 60 deg/s took the tornado up to the lock point;
# unlocked it chased some other target. The launch direction is right (owner override = the guardian's physics orientation applied
# to (0,0,-1), 0x14039ba60). Now homingAngle 0 on these 11 rows: straight along the guardian's facing (a locked guardian faces the

PUSH_OWNER = {'lockShootLimitAng': 0, 'isOwnerOverrideInitAngle': 1, 'homingAngle': 0}
for b in (1262640, 1262641, 1262642, 1262643, 1262645, 1262650, 1262651, 1262709, 1262710, 1262711, 1262712):
    made = [op for op in ops if op['type'] == 'cloneMatchingRow' and op['targetParam'] == 'Bullet' and op['targetRowId'] == b]
    assert len(made) == 1, b
    made[0]['fieldOverrides'] = dict(made[0]['fieldOverrides'], **PUSH_OWNER)
PUSH_LAUNCH = [(1262860, 1262640, 600000970, GALE_ROOT_ATK, '推风 龙卷风'), (1262861, 1262641, 600000971, GALE_ROOT_ATK, '推风（长风）龙卷风'),
               (1262862, 1262642, 600000972, GALE_ROOT_ATK, '推风（暴风）龙卷风'), (1262863, 1262643, 600000973, GALE_ROOT_ATK, '推风（暴风、长风）龙卷风'),
               (1262864, 1262645, 600000975, 1, '回春之风 推风 发射'), (1262865, 1262650, 600000977, 690000001, '风爆 推出'),
               (1262866, 1262651, 600000978, 690000001, '风爆（长风）推出')]
for nid, child, bpc, atk, what in PUSH_LAUNCH:
    assert G6_BPC[bpc] == child, bpc
    clone('Bullet', 30901000, {'HitBulletID': 30901001}, nid, {'HitBulletID': child, 'atkId_Bullet': atk},
          name=f'夜咒 守护者树 {what} 起手（30901000 副本，0.05 秒）')
    want('Bullet', nid, f'天赋树 守护者 {what} 起手（30901000 副本）')
    made = [op for op in ops if op['type'] == 'cloneMatchingRow' and op['targetParam'] == 'BehaviorParam_PC' and op['targetRowId'] == bpc]
    assert len(made) == 1, bpc
    made[0]['fieldOverrides'] = dict(made[0]['fieldOverrides'], refId=nid)

# pushbeast1130
# no ground slide any more. pushfloor1129's slide (FollowType 4 + gravity 100) rode the 4.5／5 m tornado 4.5／5 m above the ground
# (a bullet's hit sphere is also its map ball: 0x140355480 puts it back one radius from the contact) and stalled a small ball
# (pushsplit1130 tried a 0.3 m rider + a map-passing hit twin from dummy 13: the rider stayed where it was born; dropped, the
# reserved ids 1262895..1262902 stay unused). Now the 11 MOTION rows fly like the Divine Beast Tornado 210773000 (FollowType 0, no
# gravity, 10 m/s for 5 m then -7 down to 2, 1.5 s) but pass the map (born on the floor at 270, it would land at once; vanilla
# 30901001 passes too) and keep no homing (pushstraight1129); 回春之风／风爆's launchers also pass objects so they end where the
# tornado ends; the pulses go back to 30901114's own non-sliding map-passing. pushfloor1129's gravity is off again.

PUSH_FLY = {'life': 1.5, 'dist': 5, 'initVellocity': 10, 'maxVellocity': 10, 'minVellocity': 2, 'accelInRange': -1, 'accelOutRange': -7,
            'FollowType': 0, 'isPenetrateMap': 1, 'gravityInRange': 0, 'gravityOutRange': 0}
PULSE_FLY = {'FollowType': 0, 'isPenetrateMap': 1, 'gravityInRange': 0, 'gravityOutRange': 0}
for b, over in [(b, PUSH_FLY) for b in (1262640, 1262641, 1262642, 1262643, 1262709, 1262710, 1262711, 1262712)] +                [(b, dict(PUSH_FLY, isPenetrateObj=1)) for b in (1262645, 1262650, 1262651)] + [(b, PULSE_FLY) for b in (1262706, 1262707)]:
    made = [op for op in ops if op['type'] == 'cloneMatchingRow' and op['targetParam'] == 'Bullet' and op['targetRowId'] == b]
    assert len(made) == 1, b
    made[0]['fieldOverrides'] = dict(made[0]['fieldOverrides'], **over)
# burstdirect1130 风爆 had never been seen .
# Fewer hops: the throw 1262650 ends straight in the blast 1262654 (was via the 0.05 s timer 1262652 and the 0.06 s relay 1262680),
# 长风's 7 s timer 1262653 too (was via 1262680), and that timer drops what it took over from 30901110's throw (dist 3,
# gravityOutRange 999, shootAngleXZ -8; harmless at speed 0 -- 0x14034ff5c compares the bullet's own travelled distance --
# but now the shape of vanilla's 72 speed-0 timers). 1262652／1262680 are unreachable. Before: data/burstdirect1130-pre/.

# [pushstop1130 below: 1262650 goes back through 1262652, now a 1 s timer that ends straight in the blast]
STILL_TIMER = {'dist': 0, 'gravityOutRange': 0, 'shootAngleXZ': 0}
BURST_DIRECT = {1262652: dict(STILL_TIMER, life=1, HitBulletID=1262654), 1262653: dict(STILL_TIMER, HitBulletID=1262654)}
for b, over in BURST_DIRECT.items():
    made = [op for op in ops if op['type'] == 'cloneMatchingRow' and op['targetParam'] == 'Bullet' and op['targetRowId'] == b]
    assert len(made) == 1, b
    made[0]['fieldOverrides'] = dict(made[0]['fieldOverrides'], **over)
# pushstop1130
# the 8 tornadoes stop on the first enemy (not through characters, a fixed 2 m hit ball instead of 0.1 -> 4.5／5; no enemy = the
# full 1.5 s flight) and put the normal effect down where they stop. The flight only carries 长风's blank root (GALE_ROOT_ATK, no
# 701520); the main hit moves to the whirlwind put down at the stop: 30901001 (plain), 1262895 (暴风: 1262541 without 烈风's marker
# 1262558, which the tornado already put on at the throw -- one per charge), 1262686 (圣风), 1262896 (圣风＋暴风: 1262687 without the
# marker), 30901111／1262545 (长风). The tornadoes pass their speed on (isInheritSpeedToChild, so the pulses keep up) and the end

# 1262698: 0.06 s, speed 0, passes nothing on; without 30901110's dist 3／gravity 999／pitch -8); 圣风＋长风 already went through
# 1262698／1262699. 风爆's throws and 回春之风's launcher stop on the same enemy (same start, flight and 2 m ball). 风爆 bursts when the
# whirlwind ends: the plain throw goes back to the timer 1262652, 1 s (above). Ids 1262895..1262902 are this task's (reserved previously).

PUSH_STOP = {'isPenetrateChr': 0, 'hitRadius': 2, 'hitRadiusMax': 2, 'spreadTime': 0}
PUSH_STOP_TO = {1262640: (1262897, 30901001), 1262641: (1262898, 30901111), 1262642: (1262899, 1262895), 1262643: (1262900, 1262545),
                1262709: (1262901, 1262686), 1262710: (None, 1262690), 1262711: (1262902, 1262896), 1262712: (None, 1262691)}
clone('Bullet', 30901001, {'sfxId_Bullet': 900009, 'life': 1}, 1262895, dict(STORM[30901001], spEffectIDForShooter=0),
      name='夜咒 守护者树 推风（暴风）停下旋风（30901001 副本，无烈风标记）')
want('Bullet', 1262895, '天赋树 守护者 推风（暴风）停下旋风（30901001 副本）')
clone('Bullet', 30901001, {'sfxId_Bullet': 900009, 'life': 1}, 1262896,
      dict(STORM[30901001], spEffectIDForShooter=0, atkId_Bullet=HOLY_ATK[1262540], sfxId_Bullet=89104909),
      name='夜咒 守护者树 圣风 推风（暴风）停下旋风（30901001 副本，无烈风标记）')
want('Bullet', 1262896, '天赋树 守护者 圣风 推风（暴风）停下旋风（30901001 副本）')
for b, (relay, whirl) in PUSH_STOP_TO.items():
    made = [op for op in ops if op['type'] == 'cloneMatchingRow' and op['targetParam'] == 'Bullet' and op['targetRowId'] == b]
    assert len(made) == 1, b
    made[0]['fieldOverrides'] = dict(made[0]['fieldOverrides'], **PUSH_STOP, atkId_Bullet=GALE_ROOT_ATK, spEffectId0=0,
                                     **({'HitBulletID': relay} if relay else {}))
    if relay:
        clone('Bullet', 30901110, {'HitBulletID': 30901111, 'initVellocity': 50}, relay,
              dict({'initVellocity': 0, 'maxVellocity': 0, 'minVellocity': 0, 'life': 0.06, 'hitRadius': 0, 'hitRadiusMax': 0, 'launchConditionType': 0,
                    'HitBulletID': whirl, 'isPenetrateObj': 1, 'isPenetrateMap': 1, 'atkId_Bullet': GALE_ROOT_ATK}, **STILL_TIMER),
              name=f'夜咒 守护者树 推风 停下中转（0.06 秒，不传速度 → {whirl}）')
        want('Bullet', relay, f'天赋树 守护者 推风 停下中转（30901110 副本）')
for b in (1262645, 1262650, 1262651):
    made = [op for op in ops if op['type'] == 'cloneMatchingRow' and op['targetParam'] == 'Bullet' and op['targetRowId'] == b]
    assert len(made) == 1, b
    made[0]['fieldOverrides'] = dict(made[0]['fieldOverrides'], isPenetrateChr=0, hitRadius=2, hitRadiusMax=2)
# pushfar1130
# the same speed curve flies 10 m before slowing (was 5) for 2 s (was 1.5): about 15 m (was 11); the stop ball 2 -> 1 m, on all

for b in list(PUSH_STOP_TO) + [1262645, 1262650, 1262651]:
    made = [op for op in ops if op['type'] == 'cloneMatchingRow' and op['targetParam'] == 'Bullet' and op['targetRowId'] == b]
    assert len(made) == 1, b
    made[0]['fieldOverrides'] = dict(made[0]['fieldOverrides'], dist=10, life=2, hitRadius=1, hitRadiusMax=1)


# The blast carries 690008 directly. Vanilla hangs its twin 690006 the same way (0.1 s blasts 4770253／4770902／4770912, delete 0,
# posture 1); all of 690008's emission is in its first 0.1 s, so the 0.3 s host doesn't cut it. 89104907 is no longer used.

made = [op for op in ops if op['type'] == 'cloneMatchingRow' and op['targetParam'] == 'Bullet' and op['targetRowId'] == 1262654]
assert len(made) == 1 and made[0]['fieldOverrides'].get('sfxId_Bullet') == 89104907, made
made[0]['fieldOverrides'] = dict(made[0]['fieldOverrides'], sfxId_Bullet=690008)
# pushdetect1130 pushstop1130 put the 11 stopping flyers on
# blank atks that don't take enemies (opposeTarget 0: GALE_ROOT_ATK, 690000001 for 风爆, 1 for 回春之风), so isPenetrateChr 0 never
# stopped them: the diagnostic GF had every tornado reach its relay after the full flight, the whirlwind ~15 m on, only 长风's
# pulses touching anyone. NR's blank atks come in pairs that differ only in opposeTarget (1／0, 690000001／690000000; 1 = takes
# enemies, no damage; vanilla's stop-on-character detectors use 0, NR's 10800000 etc. 690000000). Each flyer takes its row's
# enemy-taking twin, tags unchanged: the 8 tornadoes a new 1262903 (GALE_ROOT_ATK + opposeTarget 1), 风爆 690000000, 回春之风 0.

PUSH_STOP_ATK = 1262903
clone('AtkParam_Pc', 690000001, {'subCategory1': 122, 'atkPhysCorrection': 0, 'opposeTarget': 0}, PUSH_STOP_ATK,
      dict(GALE_TAG, opposeTarget=1), name='夜咒 守护者树 推风 龙卷风 停下用空攻击（690000001 副本＋246，打敌人不伤害）')
want('AtkParam_Pc', PUSH_STOP_ATK, '天赋树 守护者 推风 龙卷风 停下用空攻击（1262725 副本，opposeTarget 1）')
for b, (was, now) in [(t, (GALE_ROOT_ATK, PUSH_STOP_ATK)) for t in PUSH_STOP_TO] +                      [(1262645, (1, 0)), (1262650, (690000001, 690000000)), (1262651, (690000001, 690000000))]:
    made = [op for op in ops if op['type'] == 'cloneMatchingRow' and op['targetParam'] == 'Bullet' and op['targetRowId'] == b]
    # 风爆's throws inherit 690000001 from their input source 30901110 (clones read the input row, not GALE_ROOTS' edit)
    assert len(made) == 1 and made[0]['fieldOverrides'].get('atkId_Bullet', 690000001 if b in (1262650, 1262651) else None) == was, (b, made)
    made[0]['fieldOverrides'] = dict(made[0]['fieldOverrides'], atkId_Bullet=now)

# pushlong1128 took the charged main hit off 长风's four tornadoes and
# pushdetect1130 made them stop on the first enemy with a no-damage hit (PUSH_STOP_ATK). They now hit that enemy with 60 % of the
# main hit, then the relay puts down 长风's 7 s whirlwind as before: own rows 1262904–07 = copies of 1262540／1262723 (they differ
# from 600000050／1262719 only in corrections and knock-back) with corrections 60 (暴风 81 = 135 x 0.6) and the 100 rows' knock-back
# -4.5; tags 122／246 and byRate 100 stay (烈风／孤注 apply); the charged hit effect 701520 back on spEffectId0. Without 长风 the stop
# whirlwind already carries the main hit, so 1262640／1262642／1262709／1262711 keep PUSH_STOP_ATK.

PUSH60 = {1262641: (1262540, 1262904, 60, '推风（长风）'), 1262643: (1262540, 1262905, 81, '推风（暴风、长风）'),
          1262710: (1262723, 1262906, 60, '圣风 推风（长风）'), 1262712: (1262723, 1262907, 81, '圣风 推风（暴风、长风）')}
for b, (src, aid, mv, what) in PUSH60.items():
    holy = src == 1262723
    over = {k: (0 if k == ('atkPhysCorrection' if holy else 'atkDarkCorrection') else mv) for k in COR}
    if mv == 60:
        over['knockbackDist'] = -4.5
    clone('AtkParam_Pc', src, {'atkMagCorrection': 135}, aid, over, name=f'夜咒 守护者树 {what} 龙卷风 停下主击 60%（{src} 副本）')
    want('AtkParam_Pc', aid, f'天赋树 守护者 {what} 龙卷风 停下主击 60%（{src} 副本）')
    made = [op for op in ops if op['type'] == 'cloneMatchingRow' and op['targetParam'] == 'Bullet' and op['targetRowId'] == b]
    assert len(made) == 1 and made[0]['fieldOverrides'].get('atkId_Bullet') == PUSH_STOP_ATK and made[0]['fieldOverrides'].get('spEffectId0') == 0, (b, made)
    made[0]['fieldOverrides'] = dict(made[0]['fieldOverrides'], atkId_Bullet=aid, spEffectId0=701520)



# Now NpcName 98988344 仪式台 (scripts/tree/rite_name_fmg.ps1). The 7 other objects on this row show no name box (t601／t615 list
# with c1_76, the rest open their menus directly).
edit('NpcParam', 500010300, {'nameId': 1000}, {'nameId': 98988344}, name='[Interactable Object] Roundtable Generic（夜咒：名字 仪式台）')

cfg = {'schemaVersion': 2, 'conflictPolicy': 'error', 'expectedInputSha256': hashlib.sha256(base.read_bytes()).hexdigest(), 'operations': ops}
(W / 'reg' / 'heroes-on-t4.json').write_text(json.dumps(cfg, ensure_ascii=False, indent=1), encoding='utf-8')
print('ops', len(ops), 'definitions', len(definitions), 'heads', len(heads))
for rid, ch in panel:
    print('panel', rid, ch)
