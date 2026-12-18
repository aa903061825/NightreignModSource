import collections, json, re, subprocess, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit/weaponport"))
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit"))

import core, portkit as pk, port_gates as pg

WORK = Path(__file__).resolve().parent
S = WORK / 'source'
TASK = WORK.name
PREFIX = 'NRErrArts11'
POOL = 18200000
EFF = {p.relative_to(WORK/'base').as_posix(): str(p) for p in (WORK/'base').rglob('*') if p.is_file()}

# 1. Verify native status icons for 803 (Bestial boost), 1059 (Sacred enchant), 4190 (Shriek attack boost)
nr_reg = pk.Regulation('nr', Path(EFF['regulation.bin']))
nr_reg.fetch({'SpEffectParam': [1700, 1701, 1710, 1711, 1730, 1731, 1800, 1801, 20000900, 20000910, 20000920, 18620017, 513030, 4200, 4210, 4220]})
print("=== NATIVE NR BUFF ICONS CHECK ===")
for sp in [1700, 1701, 1710, 1711, 1730, 1731, 1800, 1801, 18620017, 513030, 4200, 4210, 4220]:
    r = nr_reg.get('SpEffectParam', sp)
    if r:
        c = r['cells']
        print(f"  NR SpEff {sp}: icon={c.get('iconId')} vfx={c.get('vfxId')} state={c.get('stateInfo')} endur={c.get('effectEndurance')} darkAtk={c.get('darkAttackPower')} physRate={c.get('physicsAttackRate')} atkEnemyPhys={c.get('atkEnemyDmgCorrectRate_Physics')}")

# 1B. Check HalfBlend / ChargeCancel / Shield CMSG nodes in base-cmsg-full.json
G_cmsg = core.load(WORK / 'base-cmsg-full.json')
print("\n=== HALF / CHARGECANCEL / SHIELD CMSG NODES (OffsetType==18) ===")
for n in G_cmsg['Nodes']:
    if n['OffsetType'] == 18 and (any(k in n['Name'] for k in ('Half', 'ChargeCancel')) or n['m_animId'] in (40000,40001,40005,40006,40010,40015,40020,40025,40030,40035,40040,40045)):
        print(f"  {n['m_animId']:6d} {n['Name']}")

# 2. Pick 38 free (fam=7, loc) slots for non-perfume arts (inside our already-reserved 700000812..700000875)
#    AND 23 free (fam=5, loc=800..822) slots for the 2 perfume arts (fam=5 is completely unreserved on 17900..17903)!
used_fam7_locs = {r['id'] % 1000 for r in core.rows(WORK / 'query/nr-BehaviorParam_PC.json') if r['id'] // 100000000 == 7}
used_fam5_locs = {r['id'] % 1000 for r in core.rows(WORK / 'query/nr-BehaviorParam_PC.json') if r['id'] // 100000000 == 5}
free_fam7_locs = [loc for loc in range(800, 999) if loc not in used_fam7_locs]
free_fam5_locs = [loc for loc in range(800, 999) if loc not in used_fam5_locs]
assert len(free_fam7_locs) >= 61 and len(free_fam5_locs) >= 30
# Use the first 61 available family-7 locations.
fam7_reserved_locs = free_fam7_locs[:61]
print(f"\nFree fam=7 reserved locs ({len(fam7_reserved_locs)}): {fam7_reserved_locs[0]}..{fam7_reserved_locs[-1]}")
print(f"Free fam=5 perfume locs (23): {free_fam5_locs[:23]}")

# 3. Inspect TAE actions & judges for each of the 11 arts
reader = pg.AnimationReader(pk, [core.ERR], S / 'reader', 'er')

ARTS_SPEC = [
    {
        'slot': 1, 'sourceArt': 510, 'targetArt': POOL + 1,
        'sourceType': 119, 'targetType': 330, 'sourceGroup': 719,
        'authority': 'err',
        'name': '王之践踏',
        'info': '大力踏向地面，朝前方扇形掀起多道冲击波',
        'caption': '伴随威严气势大力踏向地面的战技。能朝前方扇形掀起多道强劲冲击波，震飞路径上的敌人。',
        'iconId': 8401, 'sortGroupId': 30, 'sortId': 2075, 'usabilityTextId': 63042,
        'sparringWeaponId': 2000000, 'defaultWepAttr': 0,
        'fp': {'L1': -1, 'L2': 14, 'R1': -1, 'R2': -1},
        'hksLists': ['IsStompArts'],
        'hksTables': {'SwordArtsCategory': 'SWORD_ART_DIFF_CAT_DEFAULT', 'SwordArtPutOppositeWeapon': 'FALSE, FALSE, TRUE'},
        'dropPoolSibling': 502,
        'boundWeapon': None,
        'isPerfume': False,
        'actionFilter': '40xxx',
    },
    {
        'slot': 2, 'sourceArt': 803, 'targetArt': POOL + 2,
        'sourceType': 155, 'targetType': 334, 'sourceGroup': 755,
        'authority': 'err',
        'name': '野兽步法',
        'info': '以迅捷垫步闪避并周旋，发动后短时间内提升野兽祷告的威力',
        'caption': '永不安分的野兽们青睐的战技。能以迅捷垫步快速移动，在锁定目标时围绕目标周旋。发动后短时间内，能提升野兽祷告的威力。',
        'iconId': 8480, 'sortGroupId': 20, 'sortId': 1075, 'usabilityTextId': 63042,
        'sparringWeaponId': 1110000, 'defaultWepAttr': 0,
        'fp': {'L1': -1, 'L2': 5, 'R1': -1, 'R2': -1},
        'hksLists': ['IsRollingArts'],
        'hksTables': {'SwordArtsCategory': 'SWORD_ART_DIFF_CAT_DEFAULT', 'SwordArtPutOppositeWeapon': 'FALSE, FALSE, TRUE'},
        'dropPoolSibling': None,
        'boundWeapon': 1110000,
        'isPerfume': False,
        'actionFilter': 'rolling4008x',
    },
    {
        'slot': 3, 'sourceArt': 1059, 'targetArt': POOL + 3,
        'sourceType': 29, 'targetType': 338, 'sourceGroup': 629,
        'authority': 'err',
        'name': '米凯拉的圣光',
        'info': '以圣光包裹剑身向前突刺释放神圣光束，随后暂时为武器附加圣属性',
        'caption': '以纯净圣光包裹剑身，全力向前突刺并释放神圣光束的战技。发动后武器将维持一段时间圣属性附加效果，对死诞者尤为有效。',
        'iconId': 8331, 'sortGroupId': 80, 'sortId': 7005, 'usabilityTextId': 63044,
        'sparringWeaponId': 2200000, 'defaultWepAttr': 7,
        'fp': {'L1': -1, 'L2': 17, 'R1': -1, 'R2': -1},
        'hksLists': [],
        'hksTables': {'SwordArtsCategory': 'SWORD_ART_DIFF_CAT_DEFAULT', 'SwordArtPutOppositeWeapon': 'FALSE, FALSE, TRUE'},
        'dropPoolSibling': None,
        'boundWeapon': 2200000,
        'isPerfume': False,
        'actionFilter': '40xxx',
    },
    {
        'slot': 4, 'sourceArt': 1164, 'targetArt': POOL + 4,
        'sourceType': 77, 'targetType': 339, 'sourceGroup': 677,
        'authority': 'err',
        'name': '龙雷',
        'info': '高举武器召唤古龙的雷电劈向敌人',
        'caption': '王城古龙信仰的精英哨兵使用的战技。将武器高高举起，召唤出威力强劲的古龙雷电劈向目标。',
        'iconId': 8360, 'sortGroupId': 140, 'sortId': 13055, 'usabilityTextId': 63041,
        'sparringWeaponId': 32040000, 'defaultWepAttr': 0,
        'fp': {'L1': -1, 'L2': 12, 'R1': -1, 'R2': -1},
        'hksLists': ['IsShieldArts'],
        'hksTables': {'SwordArtsCategory': 'SWORD_ART_DIFF_CAT_DEFAULT', 'SwordArtPutOppositeWeapon': 'FALSE, FALSE, TRUE'},
        'dropPoolSibling': None,
        'boundWeapon': 32040000,
        'isPerfume': False,
        'actionFilter': 'shield40xxx',
    },
    {
        'slot': 5, 'sourceArt': 4040, 'targetArt': POOL + 5,
        'sourceType': 264, 'targetType': 340, 'sourceGroup': 864,
        'authority': 'er',
        'name': '四面火花香',
        'info': '在自身周围大范围释放香粉形成大型火花，蓄力可扩大范围与威力',
        'caption': '在自身周围大范围释放香粉，一定时间后形成大型火花的战技。借由蓄力发动能提升威力，并扩大火花的范围。火花的性质会随调香瓶的种类变化。',
        'iconId': 12266, 'sortGroupId': 20, 'sortId': 4040, 'usabilityTextId': 63004,
        'sparringWeaponId': 61500000, 'defaultWepAttr': 0,
        'fp': {'L1': -1, 'L2': 16, 'R1': -1, 'R2': -1},
        'hksLists': ['IsHalfBlendArts'],
        'hksTables': {'SwordArtsCategory': 'SWORD_ART_DIFF_CAT_DEFAULT', 'SwordArtPutOppositeWeapon': 'FALSE, FALSE, TRUE'},
        'dropPoolSibling': None,
        'boundWeapon': 'perfume_pool',
        'isPerfume': True,
        'actionFilter': '40xxx',
    },
    {
        'slot': 6, 'sourceArt': 4050, 'targetArt': POOL + 6,
        'sourceType': 265, 'targetType': 341, 'sourceGroup': 865,
        'authority': 'er',
        'name': '串联火花香',
        'info': '朝前方释放香粉，先后引爆连串大型火花，性质随调香瓶种类变化',
        'caption': '朝前方释放香粉，一定时间后形成先后出现的连串大型火花的战技。火花的性质会随调香瓶的种类变化。',
        'iconId': 12266, 'sortGroupId': 20, 'sortId': 4050, 'usabilityTextId': 63004,
        'sparringWeaponId': 61510000, 'defaultWepAttr': 0,
        'fp': {'L1': -1, 'L2': 14, 'R1': -1, 'R2': -1},
        'hksLists': [],
        'hksTables': {'SwordArtsCategory': 'SWORD_ART_DIFF_CAT_DEFAULT', 'SwordArtPutOppositeWeapon': 'FALSE, FALSE, TRUE'},
        'dropPoolSibling': None,
        'boundWeapon': 'perfume_pool',
        'isPerfume': True,
        'actionFilter': '40xxx',
    },
    {
        'slot': 7, 'sourceArt': 4060, 'targetArt': POOL + 7,
        'sourceType': 273, 'targetType': 273, 'sourceGroup': 873,
        'authority': 'er',
        'name': '野兽突袭',
        'info': '往指定方向快速踏步同时挥击，接着使出重攻击能跃起撕裂敌人',
        'caption': '如野兽般朝前后或左右快速踏步回避，同时反击敌人的战技。发动后接着使出重攻击，能跃至半空追加撕裂攻击。',
        'iconId': 60015, 'sortGroupId': 20, 'sortId': 4060, 'usabilityTextId': 63042,
        'sparringWeaponId': 9680000, 'defaultWepAttr': 0,
        'fp': {'L1': -1, 'L2': 7, 'R1': -1, 'R2': 7},
        'hksLists': ['IsRollingArts', 'IsAttackSwordArts'],
        'hksTables': {'SwordArtsCategory': 'SWORD_ART_DIFF_CAT_DEFAULT', 'SwordArtPutOppositeWeapon': 'TRUE, FALSE, TRUE'},
        'dropPoolSibling': 4070,
        'boundWeapon': None,
        'isPerfume': False,
        'actionFilter': '40xxx',
    },
    {
        'slot': 8, 'sourceArt': 4130, 'targetArt': POOL + 8,
        'sourceType': 280, 'targetType': 342, 'sourceGroup': 880,
        'authority': 'er',
        'name': '瞬雷',
        'info': '化为雷电朝前方快速突进，发动后可顺势衔接奔跑攻击',
        'caption': '侍奉葛德文的黄金骑士们使用的战技。压低身形摆出架式，将自身化为雷电朝前方快速移动，随后可顺势衔接奔跑攻击。',
        'iconId': 8610, 'sortGroupId': 20, 'sortId': 4130, 'usabilityTextId': 63042,
        'sparringWeaponId': 2000000, 'defaultWepAttr': 0,
        'fp': {'L1': -1, 'L2': 8, 'R1': -1, 'R2': -1},
        'hksLists': [],
        'hksTables': {'SwordArtsCategory': 'SWORD_ART_DIFF_CAT_DEFAULT', 'SwordArtPutOppositeWeapon': 'FALSE, FALSE, TRUE'},
        'dropPoolSibling': 213,
        'boundWeapon': None,
        'isPerfume': False,
        'actionFilter': '40xxx',
    },
    {
        'slot': 9, 'sourceArt': 4180, 'targetArt': POOL + 9,
        'sourceType': 285, 'targetType': 343, 'sourceGroup': 885,
        'authority': 'er',
        'name': '尊矣卡利亚',
        'info': '将剑身化为魔力大剑下劈，再次发动可大范围横扫，皆可蓄力强化',
        'caption': '卡利亚王室成员传承而来的战技。将剑身化为魔力大剑向下挥舞，再次发动能使出大范围水平横扫。上述攻击皆能借由蓄力提升威力。',
        'iconId': 8345, 'sortGroupId': 40, 'sortId': 3045, 'usabilityTextId': 63022,
        'sparringWeaponId': 2000000, 'defaultWepAttr': 8,
        'fp': {'L1': -1, 'L2': 30, 'R1': -1, 'R2': 12},
        'hksLists': [],
        'hksTables': {'SwordArtsCategory': 'SWORD_ART_DIFF_CAT_DEFAULT', 'SwordArtPutOppositeWeapon': 'TRUE, FALSE, TRUE'},
        'dropPoolSibling': 218,
        'boundWeapon': None,
        'isPerfume': False,
        'actionFilter': '40xxx',
    },
    {
        'slot': 10, 'sourceArt': 4190, 'targetArt': POOL + 10,
        'sourceType': 286, 'targetType': 286, 'sourceGroup': 886,
        'authority': 'er',
        'name': '悲恸惨叫',
        'info': '发出悲恸惨叫震慑周围敌人并提升攻击力，自身血量越低增幅越高',
        'caption': '遭受蹂躏的人们使用的战技。惨叫出声让周围敌人陷入硬直，并唤起深仇大恨提升物理攻击力。自身的血量越低，攻击力的提升越显著。',
        'iconId': 8441, 'sortGroupId': 10, 'sortId': 105, 'usabilityTextId': 63040,
        'sparringWeaponId': 14000000, 'defaultWepAttr': 0,
        'fp': {'L1': -1, 'L2': 19, 'R1': -1, 'R2': -1},
        'hksLists': ['IsRoarArts'],
        'hksTables': {'SwordArtsCategory': 'SWORD_ART_DIFF_CAT_DEFAULT', 'SwordArtPutOppositeWeapon': 'FALSE, FALSE, TRUE'},
        'dropPoolSibling': 651,
        'boundWeapon': None,
        'isPerfume': False,
        'actionFilter': '40xxx',
    },
    {
        'slot': 11, 'sourceArt': 4220, 'targetArt': POOL + 11,
        'sourceType': 364, 'targetType': 364, 'sourceGroup': 964,
        'authority': 'er',
        'name': '唤起灵火',
        'info': '挥出灵火攻击前方，接着使出轻攻击能释放灵火波，重攻击能引发爆炸',
        'caption': '在指向前方的武器召唤灵火的战技。接着使出轻攻击能沿地面挥出灵火波，使出重攻击能引发大范围灵火爆炸。',
        'iconId': 8548, 'sortGroupId': 200, 'sortId': 20155, 'usabilityTextId': 63042,
        'sparringWeaponId': 24050000, 'defaultWepAttr': 0,
        'fp': {'L1': -1, 'L2': 15, 'R1': 10, 'R2': 10},
        'hksLists': [],
        'hksTables': {'SwordArtsCategory': 'SWORD_ART_DIFF_CAT_DEFAULT', 'SwordArtPutOppositeWeapon': 'TRUE, FALSE, TRUE'},
        'dropPoolSibling': 1048,
        'boundWeapon': 24050000,
        'isPerfume': False,
        'actionFilter': '40xxx',
    },
]

# Populate exact actions, target action IDs inside ONE shared private TAE group (a116.tae),
# and collision-free judges (fam=7 for non-perfume, fam=5 for perfume)!
SHARED_GROUP = 116

# Base offset inside a116.tae (all strictly within 40000..49999, preserving 40000/40010/40020/40030/40040/40080 for DoesAnimExist!)
def target_action_id(slot, src_aid):
    if slot == 1:
        return src_aid  # 40000, 40005
    if slot == 2:
        return src_aid  # 40080..40088
    if slot == 4 and src_aid >= 40030:
        return src_aid  # 40030, 40035, 40040, 40045
    if slot == 11 and src_aid in (40010, 40015, 40020, 40025):
        return src_aid  # 40010, 40015, 40020, 40025
    # Otherwise offset by (1000 + slot * 100): slot 3->41300, 4->41400, 5->41500, 6->41600, 7->41700, 8->41800, 9->41900, 10->42000, 11->42100
    return 41000 + slot * 100 + (src_aid - 40000)

loc7_iter = iter(fam7_reserved_locs)
loc5_iter = iter(free_fam5_locs)
seen_target_aids = {}
for art in ARTS_SPEC:
    ta = reader.tae(art['sourceGroup']) or {}
    actions = []
    action_map = {}
    judges = set()
    for aid, a in sorted(ta.items()):
        if art['actionFilter'] == 'rolling4008x' and not (40080 <= aid <= 40088):
            continue
        elif art['actionFilter'] == 'shield40xxx' and aid < 40000:
            continue
        elif art['actionFilter'] == '40xxx' and not (40000 <= aid < 41000):
            continue
        taid = target_action_id(art['slot'], aid)
        assert 40000 <= taid < 50000, (art['slot'], aid, taid)
        assert taid not in seen_target_aids, f"Duplicate target action {taid}: {seen_target_aids[taid]} vs {art['slot']}"
        seen_target_aids[taid] = (art['slot'], aid)
        actions.append(aid)
        action_map[str(aid)] = taid
        for ev in a.get('Events', []):
            if ev['Type'] in (1, 2):
                j = (ev.get('Parameters') or {}).get('BehaviorJudgeID', -1)
                if j >= 1000:
                    judges.add(j)
    art['targetGroup'] = SHARED_GROUP
    art['actions'] = actions
    art['actionMap'] = action_map
    if art['isPerfume']:
        art['judgeMap'] = {str(j): 5000 + next(loc5_iter) for j in sorted(judges)}
    else:
        art['judgeMap'] = {str(j): 7000 + next(loc7_iter) for j in sorted(judges)}
    print(f"  Slot {art['slot']:2d} {art['name']} (src {art['sourceArt']} -> {art['targetArt']}, type {art['sourceType']}->{art['targetType']}, grp a{SHARED_GROUP:03d}): actions={len(actions)} targetAids={sorted(action_map.values())[:4]}.. judges={len(art['judgeMap'])}")

# Collect exact BehaviorParam_PC ranges to reserve!
route_var = 'AddDamageIndex'
planned_owners = [f'BEHAVIOR_VARIABLE:chr/c0000.behbnd.dcx:7000500:{route_var}']

vc = core.load(S / 'var-consumers.json')
core.save(WORK / 'variables.json', dict(sourceGraphSha256=vc['InputSha256'], roles={'skill': route_var}, plannedOwners=planned_owners))
core.save(WORK / 'design.json', ARTS_SPEC)

# Save cost-overrides.json (Rule 3A audit record)
cost_overrides = {
    'rule': '3A',
    'erDlc7Authority': 'ER regulation.bin (exact ER vanilla FP, stamina, Bullet & AtkParam_Pc values; measured NR/ER median = 1.000)',
    'errOnly4Authority': 'ERR regulation.bin scaled by 3A measured ratios: FP / 24.5, stamina / 10, atkStam * 0.100, atkSuperArmor * 1.000, atkPhys * 0.488, atkThun * 0.426, atkDark * 0.394',
    'arts': {str(a['sourceArt']): {'targetArt': a['targetArt'], 'name': a['name'], 'authority': a['authority'], 'fp': a['fp']} for a in ARTS_SPEC}
}
core.save(WORK / 'cost-overrides.json', cost_overrides)
