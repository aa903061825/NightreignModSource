"""Build the Undertaker tree and common equipment choices from local equipment and talent tables."""
import json
from pathlib import Path

import card_fit

HERE = Path(__file__).resolve().parent
YY = HERE.parents[1] / 'inputs/scripts'
C = ' 通用→遗物'


def node(i, br, name, par, desc, src, typ='normal', cost=None, ranks=1, excl=None, opts=None, icon=None, form=None, alt=None):
    if cost is None:
        cost = 3 if typ == 'key' else 0 if typ.startswith('pick') or typ in ('info', 'form') else 1
    n = {'id': 'ut_' + i, 'branch': br, 'name': name, 'type': typ, 'cost': cost, 'ranks': ranks,
         'parents': [p if p == 'ult' else 'ut_' + p for p in par], 'excl': excl, 'onlyUlt': [],
         'desc': desc, 'src': src}
    if form:   # r63: a list = several 技艺
        n['onlyForm'] = list(form) if isinstance(form, (list, tuple)) else [form]
    if alt:   # r53: the node as another 技艺 shows it (same slot and points, its own name / card / glyph)
        # v27: '+名字' = shown once that node is taken (圣枪 → 猩红枪 with 血染穿刺), whatever the 技艺
        n['alt'] = [{'forms': [], 'need': f[1:], 'name': a, 'icon': ic} if f.startswith('+') else
                    {'forms': [f], 'name': a, 'icon': ic} for f, a, ic in alt]
    if icon:
        n['icon'] = icon
    if opts:
        n['options'] = [{'name': a, 'desc': b, 'cost': 0, 'src': c} for a, b, c in opts]
    return n


def carry(names):
    return [(x, f'出击时，会持有“{x}”', 'r') for x in names]


SK, UL, AB, GE = '技艺', '绝招', '能力', '属性'   # r16: 属性 = the map's 4th branch (出击)
# pool of weapon categories; 送葬者's own 槌 is the free default. The 战技 a category can take = ER's own ashes of war
# (EquipParamGem canMountWep_*, scripts/r20_gem_compat.py → data/skill-weapon-compat.json; the ids match NR's
# SwordArtsParam / ArtsName). For 槌 this is the same 15 as NR's own isStartSkill_Undertaker list (r19).
WEAPONS = [   # (option, gear tag, icon = the game's weapon-category icon)
    ('槌', '槌', 'M40055'), ('大槌', '大槌', 'M40056'), ('直剑', '直剑', 'M40051'), ('大剑', '大剑', 'M40052'),
    ('特大剑', '特大剑', 'M40061'), ('曲剑', '曲剑', 'M40053'), ('斧', '斧', 'M40057'), ('大斧', '大斧', 'M40058'),
    ('轻大剑', '轻大剑', 'I22185'), ('反手剑', '反手剑', 'I12271'), ('巨剑', '特大剑', 'I10120')]
POOL = [w for w, _, _ in WEAPONS]
_COMPAT = json.loads((YY.parent / 'data/skill-weapon-compat.json').read_text(encoding='utf-8'))
# categories the game's own drop tables roll it on (SwordArtsTableParam x the weapons using each table, t5), plus for the six

# data/v32-gear.json.
V32 = json.loads((HERE.parent.parent / 'data/v32-gear.json').read_text(encoding='utf-8'))
# drop-table reach above, every melee category where the skill fits the weapon. Any skill plays on any weapon (c0000.hks
# SwordArtsCategory falls back to the default clip; Abyss GearApply writes it past the 2105 type gate), so this is about fit:
#   blade skills -> every blade (the quick flurries 双吻毒蛾／水鸟乱舞 not on 特大剑); thrusts stay on what can thrust;
#   skills not tied to the weapon's shape -> every melee category; 狮子斩 / 祈祷一击 also on the other heavy swings;
#   轻大剑 takes whatever 直剑, 大剑 or 刀 takes (居合 included).
BLADES = ['短剑', '直剑', '大剑', '特大剑', '轻大剑', '曲剑', '大曲剑', '刀', '刺剑', '重刺剑', '反手剑']   # 反手剑
MELEE = BLADES + ['槌', '大槌', '斧', '大斧', '特大武器', '连枷', '矛', '戟', '拳套', '钩爪']
OPEN_1123 = {'血刃': BLADES, '辉剑圆阵': BLADES, '切腹': BLADES,
             '双吻毒蛾': [c for c in BLADES if c != '特大剑'], '水鸟乱舞': [c for c in BLADES if c != '特大剑'],
             '雷击斩': BLADES + ['连枷', '戟'],
             '神圣刀刃': MELEE, '重力': MELEE, '炎击': MELEE, '寒气冻雾': MELEE, '毒雾': MELEE, '战吼': MELEE,
             '回旋斩': MELEE, '箭步': MELEE,
             '狮子斩': ['斧', '槌', '戟', '重刺剑'], '祈祷一击': ['斧']}
# upward cut or a thrust: the long straight blades. After the v32 six, so the saved option indexes keep.
V32['arts']['准备架式'] = {'id': 115, 'icon': 'I08314'}
V32['compat']['准备架式'] = ['直剑', '大剑', '特大剑', '轻大剑', '刀']
for _s, _cs in OPEN_1123.items():
    V32['compat'][_s] += [c for c in _cs if c not in V32['compat'][_s]]
for _s, _cs in V32['compat'].items():
    if '轻大剑' not in _cs and {'直剑', '大剑', '刀'} & set(_cs):
        _cs.append('轻大剑')
# saved picks are option indexes: options that were there before sun1123 keep their place, new ones go after (by id)
PICK_ORDER = json.loads((HERE.parent.parent / 'data/pick-order-t44.json').read_text(encoding='utf-8'))['order']


def keep_order(node_id, names, key=None):
    old = PICK_ORDER.get(node_id, [])
    assert set(old) <= set(names), (node_id, set(old) - set(names))   # dropping one would move every later index
    new = [x for x in names if x not in old]
    return old + (sorted(new, key=key) if key else new)
# spell icons — the game's own item art and numbers (scripts/r25_gear_view.py). view.role: 1 weapon in hand, 2 extra weapon,
# 3 a 战技 (shown on the weapon in hand), 4 a spell (shown on the 手杖 / 圣印记)
GEAR = json.loads((YY.parent / 'data/r25-gear-view.json').read_text(encoding='utf-8'))
# 2101) only lands on a [Hero] weapon (EquipParamWeapon isHeroPointCorrect), which only her 槌 was. The other seven options
# give hero-flagged copies, same model / looks / numbers (NightCurse task v60: EquipParamWeapon 12600000..12660000, names
# 渡夜者的… in item_dlc01 WeaponName / WeaponCaption).
HERO_COPIES = {'大槌': 12600000, '直剑': 12610000, '大剑': 12620000, '特大剑': 12630000, '曲剑': 12640000, '斧': 12650000,
               '大斧': 12660000, '轻大剑': 12860000, '反手剑': 12890000, '巨剑': 12910000}   # v32: 轻大剑 = 仕女剑 67500000 (trees.py makes the copy, rarity 0)
_lgs = V32['wep']['67500000']
GEAR['weapons']['轻大剑'] = {'id': 67500000, 'name': V32['wn']['67500000'], 'icon': f'I{_lgs["iconId"]:05d}', 'stat': '攻击',
                            'atk': sum(round(_lgs[k] * 0.75) for k in ('attackBasePhysics', 'attackBaseMagic', 'attackBaseFire', 'attackBaseThunder', 'attackBaseDark')),   # the copy's x0.75 (heroes_reg)
                            'status': '', 'rarity': 0, 'art': {'name': V32['an'][str(_lgs['swordArtsParamId'])], 'icon': 'I60019'}}
# 反手剑: the ported 6450000, its copy 12890000 (x0.75, rarity 0) the same way
_bhb = V32['wep']['6450000']
GEAR['weapons']['反手剑'] = {'id': 6450000, 'name': V32['wn']['6450000'], 'icon': f'I{_bhb["iconId"]:05d}', 'stat': '攻击',
                            'atk': round(_bhb['attackBasePhysics'] * 0.75), 'status': '', 'rarity': 0,
                            'art': {'name': V32['an'][str(_bhb['swordArtsParamId'])], 'icon': 'I60017'}}
GEAR['arts'][V32['an'][str(_bhb['swordArtsParamId'])]] = 'I60017'   # 盲击 (SwordArtsParam 4090 iconId)
GEAR['arts'][V32['an'][str(_lgs['swordArtsParamId'])]] = 'I60019'   # 单翼架式 (SwordArtsParam 4120 iconId; the package's menu art)
# 巨剑: the vanilla 4000000, its copy 12910000, same numbers
GEAR['weapons']['巨剑'] = {'id': 4000000, 'name': '巨剑', 'icon': 'I10120', 'stat': '攻击', 'atk': 109, 'status': '', 'rarity': 0, 'art': GEAR['weapons']['特大剑']['art']}
# hero flag: 武器附加 belongs to the weapon in hand), and the 混种大剑 copy is just 渡夜者的大剑.
EXTRA_COPIES = {'手杖': 12670000, '大盾': 12680000}
# 弩／短弓／大弓 (trees.py makes the copies; same view as the other heroes')
GEAR['weapons'].update({'弩': {'id': 43000000, 'name': '士兵弩', 'icon': 'I11120', 'stat': '攻击', 'atk': 148, 'status': '', 'rarity': 0, 'art': {'name': '踢击', 'icon': 'I08402'}},
                        '短弓': {'id': 40000000, 'name': '短弓', 'icon': 'I11000', 'stat': '攻击', 'atk': 46, 'status': '', 'rarity': 0, 'art': {'name': '连续射击', 'icon': ''}},
                        '大弓': {'id': 42040000, 'name': '大弓', 'icon': 'I11084', 'stat': '攻击', 'atk': 116, 'status': '', 'rarity': 0, 'art': {'name': '贯穿射击', 'icon': ''}}})
EXTRA_COPIES.update({'弩': 12720000, '短弓': 12840000, '大弓': 12900000})
COPY_NAMES = {'大剑': '渡夜者的大剑'}

# the 罪人 invaders' 9201 / 9214 of the first round. The 直剑 copy 12610000 keeps 长剑's numbers, now with model 8161, 黄金树立誓 (603)
# and icon 45131. 太阳纹盾 = a new copy of 熨斗形盾 31330000 (the plain white metal 中盾, wepType 67 / motion 49 like the ERTE row)
# with model 8285, 无战技 (10) and icon 45255 (reg/sun1123). Icons: data/icons-extra (cut from the ERTE atlas icons/erstyle2).
SUN = {'直剑': {'model': 8161, 'art': 603, 'icon': 45131},
       '太阳纹盾': {'model': 8285, 'art': 10, 'icon': 45255, 'id': 12880000, 'source': 31330000}}
_NR_WEP = {r['id']: r['cells'] for r in map(json.loads, (YY.parent / 'EquipParamWeapon.jsonl').open(encoding='utf-8'))
           if r['id'] == SUN['太阳纹盾']['source']}
GEAR['weapons']['直剑'].update(icon='I45131', art={'name': '黄金树立誓', 'icon': 'I08423'})
GEAR['weapons']['太阳纹盾'] = dict(GEAR['weapons']['大盾'], id=SUN['太阳纹盾']['source'], name='太阳纹盾', icon='I45255', art=None,
                                 atk=_NR_WEP[SUN['太阳纹盾']['source']]['staminaGuardDef'])   # 防御强度 51
EXTRA_COPIES['太阳纹盾'] = SUN['太阳纹盾']['id']
COPY_NAMES.update({'直剑': '渡夜者的太阳直剑', '太阳纹盾': '渡夜者的太阳纹盾'})
for _o, _id in {**HERO_COPIES, **EXTRA_COPIES}.items():
    _w = GEAR['weapons'][_o]
    _w['source'], _w['id'], _w['name'] = _w['id'], _id, COPY_NAMES.get(_o, '渡夜者的' + _w['name'])
# glyph on every row; now each row is the item's own icon (EquipParamGoods.iconId, scripts/r27_carry_icons.py).
CARRY_ICONS = json.loads((YY.parent / 'data/r27-carry-icons.json').read_text(encoding='utf-8'))['icons']
CARRY_ICON_NODES = ('tears', 'aroma', 'throw', 'pot', 'hefty', 'grease', 'other')   # + 壶, 大壶


def weapon_view(opt, role):
    w = GEAR['weapons'][opt]
    art = w['art'] or {'name': '', 'icon': ''}
    return {'role': role, 'name': w['name'], 'icon': w['icon'], 'stat': w['stat'], 'atk': w['atk'], 'status': w['status'], 'rarity': w['rarity'],
            'art': art['name'], 'artIcon': art['icon']}
SKILL_WEAPONS = {s: (v['id'], [c for c in V32['compat'][s] if c in POOL]) for s, v in sorted(_COMPAT.items(), key=lambda kv: kv[1]['id'])}
SKILL_WEAPONS = {s: v for s, v in SKILL_WEAPONS.items() if v[1]}   # 箭雨 (bows only) has no place in this pool
# The 出击 picks offer what has a 「出击时…」 relic line — the vanilla ones plus the user's own (RelicExpansion
# component, AttachEffect 89976xxx; scripts/r34_relic_gear.py → data/r34-relic-gear.json). Each option also records the relic's
# SpEffect (start goods 2102 / start skill 2105 / start spell 2128), which is what applying the pick means in game.
RELIC = json.loads((YY.parent / 'data/r34-relic-gear.json').read_text(encoding='utf-8'))
for x in RELIC['dropArts']:   # no relic line (踢击, 白影诱惑)
    SKILL_WEAPONS.pop(x, None)
for a in RELIC['arts']:
    SKILL_WEAPONS[a['name']] = (a['id'], [c for c in V32['compat'][a['name']] if c in POOL])
    GEAR['arts'][a['name']] = a['icon']
for _n, _a in V32['arts'].items():   # v32: new ones after the old (their 2105 start rows keep their ids); 居合 (刀) is not hers
    GEAR['arts'][_n] = _a['icon']
    if any(c in POOL for c in V32['compat'][_n]):
        SKILL_WEAPONS[_n] = (_a['id'], [c for c in V32['compat'][_n] if c in POOL])
assert all(v[1] for v in SKILL_WEAPONS.values())
SKILLS = keep_order('ut_ash', list(SKILL_WEAPONS), key=lambda s: SKILL_WEAPONS[s][0])   # sun1123: 居合／准备架式 after the old
SORC = ['魔法辉剑', '卡利亚大剑', '黑夜魔砾', '熔岩球', '责罚荆棘'] + [x['name'] for x in RELIC['sorc']]
INC = ['黄金之怒', '雷电枪', '火焰啊！', '兽爪', '龙焰'] + [x['name'] for x in RELIC['inc']]
for x in RELIC['sorc'] + RELIC['inc']:
    GEAR['spells'][x['name']] = x['icon']
# staff takes a copy of 魔法辉剑's relic 7360600 with this startMagicId ('from' = 7360600's, heroes_reg pins it).
# Magic 4440 = NR's own row (MagicName 卡利亚迅剑, icon 6051 in the native menu atlas, cast TAE a480).
SORC_B3 = {'卡利亚迅剑': (4440, 'I06051')}
for _n, (_m, _i) in SORC_B3.items():
    RELIC['start'][_n] = {'sp': 7360600, 'stateInfo': 2128, 'target': _m, 'amount': 0, 'from': 4390}
    GEAR['spells'][_n] = _i
SORC += list(SORC_B3)
# (送葬者's row, shared) take a copy of 火焰啊！'s relic 7370600 with this startMagicId ('from' = 7370600's, heroes_reg pins it).
# Magic 6000 = NR's own row (MagicName 燃火, icon 6200 in the native menu atlas; native seals already roll it, MagicTable 3400100…).
INC_B3 = {'燃火': (6000, 'I06200')}
for _n, (_m, _i) in INC_B3.items():
    RELIC['start'][_n] = {'sp': 7370600, 'stateInfo': 2128, 'target': _m, 'amount': 0, 'from': 6001}
    GEAR['spells'][_n] = _i
INC += list(INC_B3)
TEARS = ['漫红结晶露滴', '红结晶露滴', '蓝结晶露滴', '斑斓硬露滴', '红泡状露滴', '珍珠泡状露滴', '涌红结晶露滴', '涌绿结晶露滴',
         '珍珠硬露滴', '连刺破露滴', '大刺破露滴', '风结晶露滴', '爆裂结晶露滴', '铅化硬露滴', '细枝破露滴', '红漩泡状露滴',
         '蓝秘密露滴', '岩刺破露滴', '带火破露滴', '带魔力破露滴', '带雷破露滴', '带圣破露滴']
TEARS += [x['name'] for x in RELIC['tears']]   # r34: 漫绿结晶露滴 (vanilla DLC relic line)
AROMA = ['振奋香', '火花香', '铁壶香药', '狂热香药', '毒发喷雾', '酸蚀喷雾']
THROW = ['火焰壶', '魔力壶', '雷电壶', '圣水壶', '兽骨毒飞刀', '结晶飞刀', '投掷匕首', '崩裂辉石', '块状重力石', '魅惑树枝']
# ones (ERR + NR's own 大怨魂壶／大燃炉壶); data/pots-v44.json (goods, merged GoodsName). A pot with no
# 出击 relic gets rows cloned from 火焰壶's relic 7121100 with its own startGoodsId and startingItemAmount = maxNum (as the relic
# rows: one click = one group, Core gives it as a full stack, RelicItems GroupAmount).
POTS = json.loads((HERE.parent.parent / 'data/pots-v44.json').read_text(encoding='utf-8'))
POT = [p['name'] for p in POTS['small']]
HEFTY = [p['name'] for p in POTS['hefty']]
THROW = [x for x in THROW if x not in POT]
# startGoodsId. Last in the list (saved picks = indexes); its block is pinned, 投掷物 comes before the pots that number by order.
RELIC['start']['扇形暗器'] = {'sp': 7121700, 'stateInfo': 2102, 'target': 1750, 'amount': 8, 'clone': True, 'from': 1700}
CARRY_ICONS['扇形暗器'] = {'goods': 1750, 'icon': 'I00622'}
CARRY_FIXED = {'扇形暗器': 1263188}
THROW.append('扇形暗器')
POT_RELIC = 7121100
for _p in POTS['small'] + POTS['hefty']:
    if _p['name'] not in RELIC['start']:
        RELIC['start'][_p['name']] = {'sp': POT_RELIC, 'stateInfo': 2102, 'target': _p['goods'], 'amount': _p['max'], 'clone': True}
    CARRY_ICONS.setdefault(_p['name'], {'goods': _p['goods'], 'icon': f"I{_p['icon']:05d}"})
GREASE = ['火油脂', '魔力油脂', '雷油脂', '圣油脂', '坚盾油脂']
# from 火油脂's relic 7122200 (stateInfo 2102, 2 a group, as 火/魔力/雷/圣) with their own startGoodsId, like the pots. 'from' =
# the source row's startGoodsId (heroes_reg pins it). Icons = their EquipParamGoods.iconId, cut from the v99 menu atlas to
# data/icons-extra (Export-IconPng).
GREASE_RELIC = 7122200
GREASE_B3 = {'梅瑟莫火油脂': (2001400, 727), '龙雷油脂': (2001410, 45667), '王室魔力油脂': (2001420, 729), '黄金油脂': (2001430, 730),
             '永眠油脂': (2001450, 803), '龙飨油脂': (2001480, 731), '庆典油脂': (2001600, 777), '骤死油脂': (1380, 45708),
             '癫火油脂': (1390, 45707)}
for _n, (_g, _i) in GREASE_B3.items():
    RELIC['start'][_n] = {'sp': GREASE_RELIC, 'stateInfo': 2102, 'target': _g, 'amount': 2, 'clone': True, 'from': 1400}
    CARRY_ICONS.setdefault(_n, {'goods': _g, 'icon': f'I{_i:05d}'})
GREASE += list(GREASE_B3)
OTHER = ['石剑钥匙', '小型随身包', '召咒魂铃', '星光碎片']   # r28: the game's own name (was 小型随身包包)
OTHER += [x['name'] for x in RELIC['other']]   # r34: the user's relics (海摩裁决, 稚幼祖灵头部, 恶兆幼子像, 王室恶兆幼子像)
CARRY_ICONS.update({x['name']: {'icon': x['icon']} for x in RELIC['other'] + RELIC['tears']})

# +33/+44/+55/+66 of the element and -30..-60 physical; ailments = attack x0.85 and a fixed buildup per hit. Icons: the game's
# enchanted-weapon art (P40145..P40150) and the buildup icons (StatusIcon 20980..20986).
# the starting weapon its 质变 row (Abyss yongye_affix_weapons.h); their grade payloads no longer add attack.
ELEM = ['{攻降}原有攻击力=-25%']
AIL = ['{攻降}攻击力=-15%']
AFFIX = {
    '魔力': (7120000, 'P40146', '魔力属性攻击力', ['{魔升}魔力攻击力=+总攻击力 33%'] + ELEM),
    '火': (7120100, 'P40148', '火属性攻击力', ['{火升}火攻击力=+总攻击力 33%'] + ELEM),
    '雷': (7120200, 'P40150', '雷属性攻击力', ['{雷升}雷攻击力=+总攻击力 33%'] + ELEM),
    '圣': (7120300, 'P40145', '圣属性攻击力', ['{圣升}圣攻击力=+总攻击力 33%'] + ELEM),
    '冻伤': (7120400, 'S20983', '异常状态冻伤', ['{冻}冻伤累积=每次命中 35'] + AIL),
    '中毒': (7120500, 'S20980', '异常状态中毒', ['{毒}中毒累积=每次命中 35'] + AIL),
    '出血': (7120600, 'S20982', '异常状态出血', ['{血}出血累积=每次命中 25'] + AIL),
    '腐败': (89976040, 'S20981', '异常状态腐败', ['{腐}腐败累积=每次命中 18'] + AIL),
    '发狂': (89976080, 'S20985', '异常状态发狂', ['{狂}发狂累积=每次命中 25'] + AIL),
    '骤死': (89976800, 'S20986', '异常状态骤死', ['{死}骤死累积=每次命中 20'] + AIL),   # r59: own on-hit row 1260265, relic's 35
}
START_AFFIX = 1262350   # r57: 1262350 + 5 i (+1..+4 = the grade payloads), up to 1262399
# lines AttachEffect 6630000 + 100 k -> SpEffect 7630000 + 100 k (stateInfo 2122 weaponTypeDiscovery, exclusivityId 202),
# k = 0..32 in this order (data/r64/latent-ae.json). Our copies sit at 1262210 + k (the free stretch of the DLL's start band).
# Icons: the game's weapon-category glyphs; it has none for 弩炮 (the 弩 one stands in).
LATENT = [('短剑', 'M40050'), ('直剑', 'M40051'), ('大剑', 'M40052'), ('特大剑', 'M40061'), ('曲剑', 'M40053'), ('大曲剑', 'M40054'),
          ('刀', 'M40073'), ('双头剑', 'M40074'), ('刺剑', 'M40071'), ('重刺剑', 'M40072'), ('斧', 'M40057'), ('大斧', 'M40058'),
          ('槌', 'M40055'), ('大槌', 'M40056'), ('连枷', 'M40076'), ('矛', 'M40059'), ('大矛', 'M40060'), ('戟', 'M40077'),
          ('镰刀', 'M40075'), ('拳头', 'M40063'), ('钩爪', 'M40079'), ('软鞭', 'M40062'), ('特大武器', 'M40078'), ('弓', 'M40068'),
          ('大弓', 'M40093'), ('弩', 'M40094'), ('弩炮', 'M40094'), ('小盾', 'M40091'), ('中盾', 'M40064'), ('大盾', 'M40065'),
          ('手杖', 'M40066'), ('圣印记', 'M40067'), ('火把', 'M40092')]
assert len(LATENT) == 33
START_LATENT, LATENT_RELIC = 1262210, 7630000
LATENT_RELICS = [LATENT_RELIC + 100 * k for k in range(len(LATENT))]
# weaponTypeDiscovery 93 / 94 / 92 / 95 / 90); the game has no category glyph for them: pale silhouettes of a weapon of the
# type (仕女剑, 大刀, 反手剑, 野兽爪, 决斗盾) in the glyphs' style, C83300..C83304 (data/icons-r66/v32_latent_glyphs.py).
# Copies 1262243..1262247.
for _n, _ic, _sp in (('轻大剑', 'C83300', 7633300), ('大太刀', 'C83301', 7633400), ('反手剑', 'C83302', 7633500),
                     ('兽爪', 'C83303', 8979500), ('穿刺盾', 'C83304', 8979503)):
    LATENT.append((_n, _ic))
    LATENT_RELICS.append(_sp)
# (wepType 89 / 88) have no relic row: copies 1262248 / 1262249 are 1262247 (穿刺盾's copy of 8979503) with
# weaponTypeDiscovery 89 / 88, and the 37 discovery tables get their rows. Glyphs C83305 / C83306 (same recipe, from the
# weapons' own item icons 12262 / 12260).
for _n, _ic in (('调香瓶', 'C83305'), ('格斗术', 'C83306')):
    LATENT.append((_n, _ic))
    LATENT_RELICS.append(8979503)
assert START_LATENT + len(LATENT) - 1 == 1262249 < 1262250   # 1262250.. = 隐士's 魔法 rows (trees.py START_SORC)

# 通用出击节点 魔法学派、祷告信仰。设计=云舒赫
_SCHOOL_SPEC = json.loads((HERE.parents[1] / 'data/schools_spec.json').read_text(encoding='utf-8'))
SORC_SCHOOLS = _SCHOOL_SPEC['sorcSchools']
LEAN = [('近战', 'C80209', '近战、蓄力、战技、致命一击'), ('远程', 'C84005', '魔法、祷告、射击、道具'), ('技艺与绝招', 'C84013', '伤害、使用次数、冷却、绝招量表'), ('异常状态', 'C81010', '出血、冻伤、腐败等异常状态'), ('生存', 'C80211', '血量、减伤、防御、闪避、圣杯瓶'), ('额外特效', 'C84205', '落雷、辉剑、风暴、血池等追加效果'), ('跳跃攻击', 'C80107', '跳跃攻击、空中闪避、跳跃减伤')]
INC_FAITHS = _SCHOOL_SPEC['incFaiths']

nodes = [
    # ================= 通用 (every hero; free)
    node('kit', GE, '行囊', [], '', 'n', 'info'),   # r16: the 出击 branch's free root
    node('class', GE, '能力倾向', ['kit'], '', 'n', 'pickSet', opts=[
        ('感应', '提升感应、灵巧，降低力气、信仰（含原词条：提升灵巧，但降低生命力、信仰）', 'n h'),
        ('信仰', '提升信仰、集中力，降低力气（含原词条：提升集中力、信仰，但降低力气）', 'n h'),
        ('力敏', '提升力气、灵巧，降低信仰', 'n')]),
    node('sorc_school', GE, '魔法学派', ['kit'], '', 'n', 'pick1', opts=[(g['name'], '', 'n') for g in SORC_SCHOOLS], icon='C84213'),
    node('inc_faith', GE, '祷告信仰', ['kit'], '', 'n', 'pick1', opts=[(g['name'], '', 'n') for g in INC_FAITHS], icon='C84208'),
    node('lean', GE, '潜在能力倾向', ['kit'], '', 'n', 'pickSet', opts=[('近战', '', 'n'), ('远程', '', 'n'), ('技艺与绝招', '', 'n'), ('异常状态', '', 'n'), ('生存', '', 'n'), ('额外特效', '', 'n'), ('跳跃攻击', '', 'n')], icon='C88013'),
    node('weapon', GE, '初始武器', ['kit'], '', 'w', 'pick1', opts=[
        (w, '', 'w') for w, _, _ in WEAPONS]),
    # (they need its 手杖／圣印记 anyway); the five carry pickers fork from one free hub  .
    # she starts with a seal, so 额外初始武器 has no seal and 祷告 hangs on 行囊 directly (no gear needed).
    node('extra', GE, '额外初始武器', ['weapon'], '', 'n', 'pick1', opts=[
        ('手杖', '', 'n'), ('大盾', '', 'n'), ('太阳纹盾', '', 'n'), ('弩', '', 'n'), ('短弓', '', 'n'), ('大弓', '', 'n')]),   # new ones last (saved index)
    node('ash', GE, '战技', ['weapon'], '', 'r', 'pick1', opts=[(s, '', 'r') for s in SKILLS]),
    # stacks every stateInfo-2101 root on the starting weapon (abyss_starter_stack.h, replaces NightreignStarterRelicStack.dll)
    node('affix', GE, '武器附加', ['weapon'], '', 'r', 'pickSet', opts=[(a, '', 'r') for a in AFFIX]),
    node('latent', GE, '潜在能力', ['weapon'], '', 'r', 'pick1', opts=[(w, '', 'r') for w, _ in LATENT], icon='M40085'),   # r65
    node('sorc', GE, '魔法', ['extra'], '', 'r', 'pick1', opts=[(s, '', 'r') for s in SORC]),
    node('inc', GE, '祷告', ['kit'], '', 'r', 'pick1', opts=[(s, '', 'r') for s in INC]),
    node('carry', GE, '携带道具', ['kit'], '', 'r', 'info'),
    node('tears', GE, '露滴', ['carry'], '出击时携带所选的露滴（可多选）', 'r', 'pickN', opts=carry(TEARS)),
    node('aroma', GE, '香药', ['carry'], '出击时携带所选的香药、喷雾（可多选）', 'r', 'pickN', opts=carry(AROMA)),
    node('throw', GE, '投掷物', ['carry'], '出击时携带所选的飞刀、石头（可多选）', 'r', 'pickN', opts=carry(THROW)),
    node('pot', GE, '壶', ['carry'], '出击时携带所选的壶（可多选）', 'r', 'pickN', opts=carry(POT)),
    node('hefty', GE, '大壶', ['carry'], '出击时携带所选的大壶（可多选）', 'r', 'pickN', opts=carry(HEFTY)),
    node('grease', GE, '油脂', ['carry'], '出击时携带所选的油脂（可多选）', 'r', 'pickN', opts=carry(GREASE)),
    node('other', GE, '其它道具', ['carry'], '出击时携带所选的道具（可多选）', 'r', 'pickN', opts=carry(OTHER)),

    # ================= 技艺 (恍惚)；r11: 起点是形态三选一（免费，像绝招节点），只显示所选形态的天赋
    node('skill', SK, '技艺', [], '', 'w', 'form', icon='T9', opts=[(f, '', 'w') for f in ('恍惚', '鲜血恍惚', '琉璃恍惚')]),
    # 不分形态
    # r23: each form has one entry and forks from it; keys may hang on either of two nodes
    # 技艺 branch's one entry; everything else (the three generic heads and each form's entry) forks from it
    # 不用加冷却了」): 16 pure-number nodes cut (宿命一击 势如破竹 磐石 不祥重压 不祥圣咏 锋芒 血之狂热 琉璃之心 背水 琉璃之刃
    # 终末葬仪 不祥重锤 猩红裁决 不祥印记 战意共鸣 异常共鸣), what hung under them moved up; mechanics 1 -> 2,
    # 黄金庇佑／猎犬之速／乘势 2 -> 3, 恍惚延绵 one rank of 2. Their flags (dll_main kBuilt) simply stay off.
    node('trance', SK, '沉沦', ['skill'], '恍惚的持续时间延长', 'w', cost=2),   # v35: 恍惚延绵 → 沉沦; v26: one rank
    node('holy', SK, '祝圣兵刃', ['trance'], '', 'n', alt=[('鲜血恍惚', '授血兵刃', 'C60000')]),   # v35: 圣槌／血槌 → 祝圣兵刃／授血兵刃
    node('quake', SK, '黄金碎地', ['holy'], '', 'x', 'key', alt=[('鲜血恍惚', '血焰碎地', 'C60001')]),   # v35: 黄金震荡／猩红震荡 → 黄金碎地／血焰碎地
    node('flow', SK, '追影', ['holy'], '', 'x', icon='C10011'),   # v35: 不息之舞 → 追影
    node('blink', SK, '黄金闪烁', ['trance'], '', 'w', cost=2, alt=[('鲜血恍惚', '化为血雾', 'C60003')]),   # v35: 血影闪烁 → 化为血雾
    node('swift', SK, '残光绽放', ['blink'], '', 'n', cost=2, alt=[('鲜血恍惚', '血雾穿身', 'C60004')]),   # v35: 圣光残影／血影割裂 → 残光绽放／血雾穿身
    # so it shows with 恍惚 only. Build: c0000.hks ExecDamage skips the IsEnhancedTranceHit dodge block when a marker
    # SpEffect is on and the player is attacking or casting; 709050's poise ×0 already keeps the action going.
    # goes on) and 闪烁换位 (blink during an action) are one node; the 强化猩红恍惚 auto-dodges now, so it shows there too
    node('steady', SK, '黄金恩宠', ['blink'], '', 'x', cost=3, form=['恍惚', '鲜血恍惚'], alt=[('鲜血恍惚', '鲜血恩宠', None)]),   # v35: 黄金庇佑／鲜血庇佑 → 黄金恩宠／鲜血恩宠
    # (Core resolve_mohg) during the trance, floor 5% instead of 20%, twice the FP per HP, plus the incantation-hit heal
    # every frame from marker SpEffects (ERR GlobalAnimationSpeedMult → AnimSpeed); the attack / cast clips' playbackSpeed
    # is bound to it (our CurvedSwords16 port already does this with NRCurvedSpiritSpeed). r20/21 was 灵巧 +10.
    node('quick', SK, '狂热', ['trance'], '', 'x', cost=3),   # v35: 猎犬之速 → 狂热
    # 燃血 makes you bleed (the 隐士 relic 7032900 already makes its own bleed: 20% max HP) and lifts 战技 damage (AtkParam tag 112)
    # until the 技艺 ends; it feeds the 猩红 「自己出血时」 nodes.
    # 以伤换攻 design), no bleed, so it no longer feeds the 猩红 「自己出血时」 nodes; 力灵战士 only.
    # blade-slash icon C40012 instead of the blood-seal scroll C20004.
    node('rush', SK, '刹那恍惚', ['quick'], '', 'n', cost=2, icon='C50009'),   # r63: was 速战
    # v30  the game's 送葬者 relic 「发动强化后的技艺时，永久提升精力上限」 (AE 7037400, NODE_AE); the unused
    # mountain-and-heart glyph of 留力 (spare)
    node('breath', SK, '不竭之息', ['trance'], '', 'w', icon='C20001'),
    node('ease', SK, '游刃有余', ['breath'], '', 'n', cost=2, form=['恍惚', '鲜血恍惚'], icon='C89015'),   # v2: 2 points
    # 恍惚：力信
    # 鲜血恍惚：感应出血
    # the entry now raises 猩红恍惚's own bleed, 溅血 turns your own bleed into a weapon, 血海 spreads it. 血债血偿 is the user's
    # 「自身出血时 临时获得一次终极技能，终极技能不再无敌」 (was 自己出血时绝招量表 +25%, the same idea weaker): the window is
    # 感知力量's own (发动绝招 without the gauge); the 绝招's invincibility has to be gated off (x).
    node('bleed', SK, '放血', ['trance'], '', 'n', cost=2, form='鲜血恍惚'),
    node('debt', SK, '鲜血献祭', ['bleed'], '', 'x', 'key'),   # v35: 血债血偿 → 鲜血献祭; v27: 溅血 cut
    node('sea', SK, '鲜血欢愉', ['trance'], '', 'x', 'key', form='鲜血恍惚'),   # v35: 血海 → 鲜血欢愉; v26: 血之狂热 cut
    # 琉璃恍惚：力灵
    node('perfect', SK, '琉璃迸裂', ['trance'], '', 'w', 'key', form='琉璃恍惚'),   # r38: was 完美玻璃 (持续攻击 20% → 30%)

    # ================= 绝招 (不祥一击)；r23: two hubs instead of five spokes; r24: three — 追魂 (retry), 最后一程 (damage,
    # 最后一程 (generic hubs) fork from it with its own two
    node('mend', UL, '安魂之触', ['ult'], '', 'h'),   # v35: 骨触愈合 → 安魂之触; 不分方向
    # the enemy (conditionHp 30, damage taken up) and a kill trigger limited to the 绝招 (marker while it runs); unverified (x).
    # 乘势: a self stack per enemy hit — NR AtkParam hit SpEffects land on the target, so the stack needs HKS or a
    # successive-hit style counter; unverified (x). 孤注一掷: the 燃血 tiers on the 绝招 (x).
    node('awaken', UL, '神启', ['mend'], '', 'x', cost=1),   # 3 -> 1
    #   # v35: 觉醒穿刺 → 神启; v26: 不祥重锤 cut
    node('surge', UL, '收割', ['mend'], '', 'x', cost=3, icon='C20013'),   # v35: 乘势 → 收割; v26: 2 -> 3
    node('allin', UL, '殉道之誓', ['mend'], '', 'x', 'key', icon='C30003'),   # v35: 舍身之誓 → 殉道之誓
    node('retry', UL, '未竟之葬', ['mend'], '', 'w', cost=2),   # v35: 追魂 → 未竟之葬; 不分方向
    node('pierce', UL, '血焰穿刺', ['retry'], '', 'n', cost=2),   # v35: 血染穿刺 → 血焰穿刺; 感应
    node('endless', UL, '无尽葬仪', ['mend'], '', 'x', 'key', icon='C50013'),   # r63: was 孤注一掷   # 力灵
    node('spear', UL, '救世骨矛', ['mend'], '', 'n', cost=2),   # v20: 1 -> 2
    node('outpour', UL, '黄金圣枪', ['mend'], '', 'n', 'key', icon='C60005', alt=[('鲜血恍惚', '血焰圣枪', 'C60002'), ('+血焰穿刺', '血焰圣枪', 'C60002')]),   # v35: 圣枪／猩红圣枪 → 黄金圣枪／血焰圣枪

    # ================= 能力 (感知力量)；r6: 起点只做说明；r23: 感知共鸣 is the one entry, the rest fork from it
    node('sense', AB, '感知力量', [], '', 'w', 'info', icon='E9'),
    node('stand', AB, '虔信不移', ['sense'], '', 'n'),   # v35: 并肩冲锋 → 虔信不移; v27: 感知共鸣 cut
    node('psalm', AB, '静默祈祷', ['sense'], '', 'n'),   # v35: 祷言共鸣 → 静默祈祷
]


# r7 final player copy. COPY[id] = (main line, [detail lines]); the card shows the main line, then each
# Dropped: 「三种技艺都适用」 (generic nodes show in every 技艺 anyway), 「强化恍惚同样适用」 (the 强化 card already says it
# carries all of 恍惚), restated conditions; kept: real limits (once per 10 s, grabs still grab, …). r23 copy: r14_backup/*.r23.py
COPY = {
    # 出击
    'kit': ('决定出击时的属性、武器、战技、法术与道具', []),
    'class': ('改变出击时的能力值', []),
    'weapon': ('改变出击时的武器', ['可选择的战技随武器类别而定']),
    'extra': ('出击时额外携带一把武器', ['携带手杖时，可选择魔法']),
    'ash': ('改变出击时武器的战技', ['更换武器后无法使用时，退回点数']),
    'affix': ('出击时的武器，附加所选的属性或异常状态', []),   # r57; r62 several at once
    'latent': ('通过潜在能力，能比较容易找到所选种类的武器', []),   # r65
    'sorc_school': ('选定一个魔法学派，强化该学派魔法并提高局内出现概率', ['学派魔法威力=+15%', '局内掉落与商店=对应学派权重提升', '设计=云舒赫']),
    'inc_faith': ('选定一种祷告信仰，强化该信仰祷告并提高局内出现概率', ['信仰祷告威力=+15%', '局内掉落与商店=对应信仰权重提升', '设计=云舒赫']),
    'lean': ('提高所选类别的潜在能力的出现概率', ['出现权重=2倍', '数值类潜在能力=1.5倍', '蓝色潜在能力=不受影响', '建议=洛斯里克大厨']),
    'sorc': ('改变出击时手杖的魔法', []),
    'inc': ('改变出击时圣印记的祷告', []),
    'carry': ('出击时携带道具', ['可占道具栏=3格', '小型随身包=道具栏 +1格']),   # v23 (fd0b7182): the bar budget (yongye_model.h CarryRoom)
    'tears': ('出击时携带露滴', ['每种最多携带=3组']),   # r33: counts
    'aroma': ('出击时携带香药、喷雾', ['每种最多携带=3组']),
    'throw': ('出击时携带飞刀、石头', ['每种最多携带=3组']),
    'pot': ('出击时携带壶', ['每种最多携带=3组']),
    'hefty': ('出击时携带大壶', ['每种最多携带=3组']),
    'grease': ('出击时携带油脂', ['每种最多携带=3组']),
    'other': ('出击时携带道具', ['每种最多携带=3组']),
    # 技艺
    'skill': ('', []),
    'trance': ('延长技艺的有效时间', ['点按=+2秒', '长按=+3秒']),   # v26: one rank
    'omen': ('恍惚发动期间，强化连击的最后一击和蓄力攻击', ['{攻}伤害=+20%']),
    'holy': ('恍惚发动期间，提升全属性攻击力，武器附加圣属性攻击力', ['{攻}全属性攻击力=+3%', '{圣升}圣属性攻击力=+30', '可与油脂叠加']),
    'press': ('恍惚发动期间，近战攻击更容易让敌人失去平衡', ['造成失去平衡的能力=+15%']),
    'quake': ('恍惚发动期间，连击的最后一击和蓄力攻击会引发黄金碎地',
              ['{圣}圣属性伤害=150', '范围=3米', '补正=信仰、力气', '冷却时间=1秒']),
    'momentum': ('提升恍惚连击时的攻击力', ['{攻}连击时攻击力=+10% → +20%']),
    'rock': ('提升恍惚的减伤率', ['{防}受到的伤害=-35% → -45%']),
    'blink': ('恍惚发动期间，自动闪避变为黄金闪烁，消失时无敌', ['翻滚=延长无敌时间']),
    'flow': ('闪避后，连击接着上一段继续', []),
    'swift': ('黄金闪烁消失和现身时，各引发一次圣光爆炸', ['{圣}圣属性伤害=100', '范围=2.5米', '普通闪避=结束时一次', '补正=信仰、力气', '伤害类别=技艺', '冷却时间=1秒']),
    'steady': ('强化恍惚发动期间，攻击、咏唱中也能闪烁；受到攻击时向后闪烁，不中断动作',
               ['闪烁距离=4.5米', '方向=朝摇杆方向，不推摇杆时向后', '冷却时间=1秒']),
    'rite': ('恍惚发动期间，快速消耗血量换取专注值，祷告命中时恢复血量',
             ['{血量降}血量消耗=每秒 15', '{专注}专注值恢复=每秒 10', '{血量}血量恢复=每次命中 2%', '血量低于5%时不再消耗']),
    'hymn': ('恍惚发动期间，强化祷告', ['{法术}祷告伤害=+20%']),   # v20: 30 -> 20
    'quick': ('恍惚发动期间，提升攻击速度与咏唱速度', ['攻击速度=+15%', '咏唱速度=同「缩短魔法、祷告的咏唱时间」']),
    'burn': ('恍惚发动期间，提升战技攻击力', ['{战技}战技伤害=+20%']),
    'breath': ('发动强化技艺时，永久提升精力上限，可叠加', ['精力上限=每层 +4%', '最多叠加=10层']),
    'ease': ('使用绝招或强化技艺后，减少精力消耗并提升精力恢复速度', ['{精力}精力消耗=-30%', '{精力}精力恢复速度=+10', '有效时间=13秒']),   # ; v2 「大招和强化技艺都行」, +10   # v30: 7037501..7037510 maxStaminaRate 1.04^n (native stacking, cap 10 = x1.48)
    'rush': ('恍惚发动期间，提升绝招量表的积累速度，但缩短技艺的有效时间', ['绝招量表积累=+50%', '技艺有效时间=-35%']),
    'sea': ('鲜血恍惚发动期间，附近有人出血时，周围的敌人也累积出血', ['{血}出血累积=150', '范围=5米']),
    'bleed': ('发动鲜血恍惚时让自己出血，提升攻击力直到技艺结束', ['{血量降}血量消耗=15% +100', '{攻}攻击力=+15%', '出血时动作不会中断']),
    'edge': ('自己出血时，周围的敌人累积出血', ['{血}出血累积=130', '范围=4米', '冷却时间=1秒']),
    'fervor': ('鲜血恍惚发动期间，提升出血累积', ['{血升}出血累积=+15%']),
    'debt': ('自己出血后，可以免费发动一次绝招，但这次绝招没有无敌', ['有效时间=出血后 10秒内', '冷却时间=30秒']),
    'thinice': ('减少琉璃恍惚增加的受到伤害', ['{防降}受到的伤害=+30% → +10%']),
    'heart': ('琉璃恍惚连击时的恢复量加倍', []),
    'backwater': ('琉璃恍惚发动期间，血量偏低时提升攻击力', ['发动条件=血量 40%以下', '{攻}攻击力=+15%']),
    'gleam': ('提升琉璃恍惚连击时的攻击力，并减少精力消耗', ['{攻}连击时攻击力=+20% → +30%', '{精力}精力消耗=-30%']),
    'perfect': ('琉璃碎裂时向四周迸射，伤害敌人并使其硬直', ['物理伤害=350', '范围=5米', '伤害类别=技艺', '碎裂后无敌=0.8秒']),
    # 绝招
    'retry': ('绝招落空时可以再发动一次，还能在空中再跳一次', ['再次发动的绝招不会再返还', '再跳一次=落空后 0.6秒内']),
    'reborn': ('以未竟之葬再次发动的绝招命中时，返还部分绝招量表', ['返还的绝招量表=30%']),
    'last': ('绝招对残血敌人伤害更高', ['{攻}对血量低于30%的敌人=+15%']),
    'endless': ('用绝招打倒敌人时，绝招量表全满', []),
    'surge': ('绝招每次命中都提升攻击力，可叠加', ['{攻}攻击力=每层 +5%', '最多叠加=5层', '有效时间=20秒']),
    'allin': ('发动绝招时用大部分血量换攻击力，血量越多提升越多', ['{血量降}血量消耗=当前的约 90%', '{攻}攻击力=满血时 +25%', '有效时间=15秒']),
    'crush': ('绝招命中后，攻击更容易让敌人失去平衡', ['造成失去平衡的能力=+20%', '有效时间=8秒']),
    'awaken': ('消耗绝招量表发动的绝招命中时，直接进入强化技艺', ['冷却时间=30秒']),   # v29: a cooldown only (Core AwakenTick; 60 -> 30 s); v20: paid casts only
    'pierce': ('绝招附加血焰，飞扑与落地命中时皆累积出血', ['{血}出血累积=每次命中 100', '黄金圣枪=变为血焰圣枪']),   # v27
    'verdict': ('发动绝招后提升出血累积，绝招本身也算', ['{血升}出血累积=+40%', '有效时间=10秒']),
    'mend': ('绝招触及的我方人物恢复血量', ['{血量}血量恢复=30%']),
    'spear': ('绝招触及倒地的我方人物时，能直接将其救起', []),   # r50: no native revive-amount field; Immortal March's revive row
    'brand': ('绝招命中后，强化祷告', ['{法术}祷告伤害=+15%', '有效时间=15秒']),
    'outpour': ('绝招命中后，落点有黄金圣枪从天而降',   # v21: the v66 spear (AtkParam 1260240)
                ['{圣}圣属性伤害=440', '范围=3米', '补正=信仰、力气', '伤害类别=绝招']),
    # 能力
    'sense': ('其他人发动绝招时，自己可以发动绝招。不需要绝招量表', []),   # v28: no cooldown, as the game's own (v26 had 30 s on the card only)   # r58: the game's own caption of 感知力量
    'echo': ('以感知力量发动绝招后，累积绝招量表', ['绝招量表=+15%']),
    'war': ('以感知力量发动绝招后，提升攻击力', ['{攻}攻击力=+10%', '有效时间=10秒']),
    'stand': ('以感知力量发动绝招后，动作不会被打断', ['有效时间=10秒', '抓取攻击=照常被抓']),
    'taint': ('以感知力量发动绝招后，提升异常状态累积', ['异常状态累积=+20%', '有效时间=10秒']),
    'psalm': ('以感知力量发动绝招时，恢复专注值', ['{专注}专注值恢复=30%']),
    'relay': ('消耗绝招量表发动绝招时，累积周围我方人物的绝招量表', ['绝招量表=+25%', '范围=10米', '冷却时间=30秒']),
}
# under 鲜血恍惚 (same slot, points and effect flag; the HKS already splits holy / blood by the form marker 1260006)
COPY_ALT = {
    'holy': ('鲜血恍惚发动期间，提升全属性攻击力，武器附加出血', ['{攻}全属性攻击力=+3%', '{血}出血累积=每次命中 30', '可与油脂叠加']),
    'quake': ('鲜血恍惚发动期间，连击的最后一击和蓄力攻击会引发血焰碎地',
              ['物理伤害=80', '{血}出血累积=80', '范围=3米', '补正=力气、感应', '冷却时间=1秒']),
    'blink': ('鲜血恍惚发动期间，翻滚和自动闪避化为血雾，消失时无敌', []),
    'steady': ('强化鲜血恍惚发动期间，攻击、咏唱中也能化雾闪避；受到攻击时向后化雾，不中断动作',
               ['闪避距离=4.5米', '方向=朝摇杆方向，不推摇杆时向后', '冷却时间=1秒']),
    'swift': ('化为血雾时，对穿过的敌人造成伤害并累积出血',
              ['物理伤害=55', '{血}出血累积=55', '范围=1.5米', '补正=力气、感应', '伤害类别=技艺', '冷却时间=1秒']),
    'outpour': ('绝招命中后，落点有血焰圣枪从天而降',   # v21: the v66 spear (AtkParam 1260242, bleed 1260238)
                ['物理伤害=210', '{血}出血累积=105', '范围=3米', '补正=力气、感应', '伤害类别=绝招']),
}
# r12 picking a 技艺 makes it the hero's 技艺 (tap = that trance; hold = its own 强化). 恍惚 / 强化恍惚 numbers are from
# the package (PlayerCommonParam, SpEffect 709050 / 709051); 玻璃恍惚 is its own state there (9489600-602). r24: the card title
# already names the 技艺, so sections say only 点按／长按 and the time; no summary that repeats the lines.
GUARD = ['动作不会被打断', '发动时，精力全满']


def enhanced(title, lines):   # r18: each 技艺 has its own 强化
    return [f'## 长按 · {title} · 15秒', '消耗全部绝招量表'] + lines


# r58: 恍惚 opens with the game's own caption of the 技艺
FORM_COPY = {
    '恍惚': ('对自己放血，唤起不祥的力量',
             ['## 点按 · 8秒', '{攻}攻击力=+10%', '{攻}连击时攻击力=再 +10%', '{防}受到的伤害=-35%', '受到的异常累积=-35%'] + GUARD
             + enhanced('强化恍惚', ['具有恍惚的全部效果', '受到攻击时自动闪避']), 'T9'),
    '鲜血恍惚': ('攻击会累积出血，但不提升攻击力',
                 ['## 点按 · 8秒', '{血}出血累积=武器每次命中 50', '魔法、祷告命中时也会累积出血，多段攻击每段较少', '{防}受到的伤害=-35%',
                  '受到的异常累积=-35%'] + GUARD
                 + enhanced('强化鲜血恍惚', ['{血}出血累积=武器每次命中 90', '{血升}出血累积=+20%', '附近有人出血时=恢复 25%血量、专注值与精力',
                                         '受到攻击时自动闪避']), 'M41160'),   # r63: auto-dodges like 强化恍惚
    # 9489601 attack x1.2 -> x1.0, consumeStaminaRate 0.1; the 强化 rows keep x1.32 / x1.2, so its card says the total
    # 点按 buildup x0.6, roots x1.3 (the successive rows keep x1.5: x1.95 after the combo); 强化 x1.2 / x1.2, cure on entering, buildup x0
    # v3  点按 attack x1.1 again (9489601), 连击 x1.2 on top
    '琉璃恍惚': ('大幅减少精力消耗，但受到的伤害增加，挨打时碎裂结束',
                 ['## 点按 · 8秒', '{精力}精力消耗=-90%', '{攻}攻击力=+10%', '{攻}连击时攻击力=再 +20%', '{防降}受到的伤害=+30%', '异常状态累积=-40%', '动作不会被打断',
                  '绝招量表积累=+30%', '连击时绝招量表积累=+95%', '连击时，恢复少量血量与专注值']
                 + enhanced('强化琉璃恍惚', ['{攻}攻击力=+20%', '{攻}连击时攻击力=再 +20%', '发动时，治愈所有异常状态', '不会累积异常状态',
                                         '具有3层琉璃，每层挡下一次攻击', '碎掉的琉璃=6秒后长回一层', '3层都碎时结束']), 'M41161'),   # r63: layers block hits and grow back   # r33: own icon
}
# The direction each node belongs to (shown under its name); info nodes say 本体.
DIRS = {'力信战士': 'holy quake flow awaken surge',   # v27: 贯穿重生 溅血 感知共鸣 死亡接力 cut; v26: the pure-number nodes are gone
        '力敏战士': 'perfect rush allin',
        '感应出血': 'sea bleed debt pierce',
        '信仰祷师': 'blink swift steady outpour psalm',
        '力敏战士、信仰祷师': 'quick', '力信战士、力敏战士': 'stand', '本体': 'skill sense'}
# r12: the directions as the map's list shows them (hover = its nodes light up, the card says how it plays)
DIR_INFO = [
    ('力信战士', '恍惚＋近战，靠连击',   # v26
     ['近战带圣属性，连击收尾引发黄金碎地', '闪避后连击接着打', '绝招打中越多攻击力越高', '终点：绝招命中直接进入强化恍惚']),
    ('力敏战士', '琉璃恍惚，以伤换攻',
     ['攻击和咏唱更快，恍惚更短但绝招量表攒得更快', '用血换攻击', '琉璃碎时迸裂伤敌']),   # v26
    ('感应出血', '鲜血恍惚，自己出血也是武器',   # v26
     ['附近有人出血时，周围的敌人也累积出血', '放血：开启鲜血恍惚时自己出血，换攻击力', '自己出血后，还能白放一次绝招',
      '绝招附加血焰，黄金圣枪变为血焰圣枪']),
    ('信仰祷师', '倾向信仰、换祷告，祷告为主',
     ['闪避变黄金闪烁，现身处爆开圣光', '绝招命中后降下黄金圣枪']),   # v28: 血祭咏唱 cut; v26
    ('不分方向', '哪个方向都用得上',
     ['技艺持续时间，强化技艺提升精力上限', '绝招落空可以再放，击杀回满量表', '绝招治疗我方、救倒地队友']),   # v26
]
DIR = {i: d for d, ids in DIRS.items() for i in ids.split()}


# 伤害类型的图标就行了？」): the stat table's name already says what a row is, so only the damage types keep their art,
# the game's framed element / ailment squares (a "升" row of that type too); the buff diamonds are gone.
STAT_ICON = {'圣': 'M40124', '魔': 'M40121', '火': 'M40122', '雷': 'M40123',
             '血': 'M40132', '冻': 'M40134', '毒': 'M40130', '腐': 'M40131', '狂': 'M40136', '死': 'M40133',
             '圣升': 'M40124', '魔升': 'M40121', '火升': 'M40122', '雷升': 'M40123', '血升': 'M40132',
             '攻': '', '攻降': '', '防': '', '防降': '', '法术': '', '战技': '',
             '血量': '', '血量降': '', '专注': '', '精力': '',
             '物': '', '范围': '', '时间': '', '冷却': '', '无敌': '', '补正': '', '绝招': '', '技艺': '', '抗性': '', '强韧': ''}


def stat(x):
    if not x.startswith('{'):
        return x
    k, rest = x[1:].split('}', 1)
    return '{' + STAT_ICON[k] + '}' + rest if STAT_ICON[k] else rest   # r58c: no icon


def weapons_row(ws):   # v17: 适用武器 as a stat while it fits one line (card_fit), else as a sentence
    v = '、'.join(ws)
    return f'适用武器={v}' if card_fit.fits('适用武器', v) else f'适用武器：{v}'


def card(main, more):   # a "## " line opens a section on the card; every other line is a "· " detail
    return main + ''.join('\n' + x if x.startswith('## ') else '\n· ' + stat(x) for x in more)


# Picker options whose text carried design notes.
OPT_COPY = {('class', '感应'): '提升感应、灵巧，但降低力气、信仰',
            ('class', '信仰'): '提升集中力、信仰，但降低力气',
            ('class', '力敏'): '提升力气、灵巧，但降低信仰',
            ('extra', '手杖'): '出击时额外携带手杖\n· 可选择魔法', ('extra', '大盾'): '出击时额外携带大盾',
            ('extra', '太阳纹盾'): '出击时额外携带太阳纹盾', **{('extra', x): f'出击时额外携带{x}' for x in ('弩', '短弓', '大弓')}}
# r19: 出击 gear. gives = what an option puts in hand, needs = one of these must be in hand, why = said when it is not.
EXTRA_GIVES = {'手杖': ['手杖']}
for w, tag, _ in WEAPONS:
    n_ash = sum(tag in ws for _, ws in SKILL_WEAPONS.values())
    OPT_COPY[('weapon', w)] = card('送葬者原本的武器' if w == '槌' else f'出击时的武器改为{w}',
                                   [f'可选择的战技={n_ash}种' if n_ash else '无法更换战技'])


def names(ws, most=4):
    return '、'.join(ws[:most]) + ('等' if len(ws) > most else '')


# r16: the 出击 picks cost points (per option)
KIT_COST = {'class': 2, 'weapon': 1, 'extra': 2, 'ash': 1, 'affix': 1, 'latent': 1, 'sorc_school': 2, 'inc_faith': 2, 'lean': 0, 'sorc': 1, 'inc': 1, 'tears': 1, 'aroma': 1, 'throw': 1,
            'grease': 1, 'other': 1, 'pot': 1, 'hefty': 2}   # 大壶 2 per click (stronger, like the v32e pouch)
KIT_ICON = ['kit', 'class', 'weapon', 'extra', 'ash', 'sorc', 'inc', 'tears', 'aroma', 'throw', 'grease', 'other']   # sheet4 order
KIT_ICON = {k: i for i, k in enumerate(KIT_ICON)} | {'carry': 14}   # r23: the hub takes sheet4's spare satchel (cell 15)
KIT_ICON['affix'] = 16   # r57: its own glyph C40016 (art-icons/cut, generated )
KIT_ICON.update({'pot': KIT_ICON['throw'], 'hefty': KIT_ICON['throw']})   # the glyph itself comes from KIT_GLYPH
KIT_GLYPH = {'class': 'C80215', 'pot': 'C83400', 'hefty': 'C83401', 'throw': 'C83402'}
# generated in data/icons-pot (gen.sh, cut.py -> data/icons-r66/cut C83400 壶 / C83401 大壶).
# pots have their own nodes; now three fanned throwing knives C83402 (data/icons-throw gen.sh, cut.py 0).
# the pouch and the reusable tools (EquipParamGoods isConsume 0, they cost FP, not themselves); tears stay 1.
CARRY_COST = {'小型随身包': 2,
              '召咒魂铃': 2, '海摩裁决': 2, '稚幼祖灵头部': 2, '恶兆幼子像': 2, '王室恶兆幼子像': 2}
for n in nodes:
    k = n['id'][3:]
    if k in KIT_ICON:
        n['icon'] = KIT_GLYPH.get(k) or f'C400{KIT_ICON[k]:02d}'
    for o in n.get('options') or []:
        if k in KIT_COST:
            o['cost'] = 0 if (k, o['name']) == ('weapon', '槌') else KIT_COST[k]
            if k == 'affix' and AFFIX[o['name']][1].startswith('S'):   # v20: 异常 (冻伤…骤死) 2 points, 属性 stay 1
                o['cost'] = 2
            if k in CARRY_ICON_NODES and o['name'] in CARRY_COST:
                o['cost'] = CARRY_COST[o['name']]
START_GOODS, CARRY_ROWS = 1262000, []   # r34: count rows of the carried items (base; + count 1..3)
CARRY_V44 = json.loads((HERE.parent.parent / 'data/carry-order-v44.json').read_text(encoding='utf-8'))['order']
START_GOODS2 = 1263000   # items added after tree 44 (壶／大壶), cloned rows; 1262000 + 4 * 52.. would reach START_PICK
START_PICK, PICK_ROWS = 1262300, []   # r34: 战技 / 祷告 rows (one per option)
# 转职 = the game's own hero stat relic: SpEffect stateInfo 2123 + heroStatusModifier -> HeroStatusParam delta rows (Lv1 row
# X000, Lv12 row X001, like 309000/309001 of 【送葬者】提升灵巧，但降低生命力、信仰 7647400). Our copies keep the relic's
# invocation state 2227 (the 送葬者 marker). 信仰 = 【送葬者】提升集中力、信仰，但降低力气 7647500 as it is (delta 309100).
# Stat deltas: (Lv1, Lv12) per stat; vanilla 309000 is dex +2/+19, vig -1/-5, fth -2/-13 (copied, so vigor is reset to 0).
#   灵巧 +2/+19, 信仰 -2/-13 = 【送葬者】提升灵巧 309000; 力气 -2/-15 = 【送葬者】提升集中力、信仰 309100;
#   力气 +1/+9 = 【守护者】提升力气、灵巧 301000 (the same shape, a main stat raised).
#   growing with level like every vanilla 提升感应 relic (r36 had a flat +18).
START_CLASS = 1262340
CLASS_ROWS = {
    '感应': {'relic': 7647400, 'mod': 309200, 'src': 309000,
             'stats': {'statVigor': (0, 0), 'statDexterity': (2, 19), 'statArcane': (2, 17), 'statStrength': (-2, -15), 'statFaith': (-2, -13)}},
    '信仰': {'relic': 7647500, 'mod': None},
    '力敏': {'relic': 7647400, 'mod': 309300, 'src': 309000,
             'stats': {'statVigor': (0, 0), 'statStrength': (1, 9), 'statDexterity': (2, 19), 'statFaith': (-2, -13)}},
}
HERO_STATUS_ROWS = []
# r35: what a 出击 gear pick changes in game (the Abyss DLL, nc_tree::GearOf): 1 = right hand 1 weapon, 2 = left hand 2
# weapon (额外初始武器), 3 = the 战技 written on the replaced weapon, 4 = the sorcery written on the 手杖.
GEAR_RIGHT, GEAR_EXTRA, GEAR_ART, GEAR_MAGIC = 1, 2, 3, 4
for n in nodes:
    k = n['id'][3:]
    main, more = COPY[k]
    n['desc'] = card(main, more)
    for a in n.get('alt') or []:   # r53
        a['desc'] = card(*COPY_ALT[k])
    if k in DIR:
        n['dir'] = DIR[k]
    if k == 'weapon':
        n['default'] = True   # r19: 送葬者's own 槌 is in hand while nothing is picked
    for o in n.get('options') or []:
        o['desc'] = OPT_COPY.get((k, o['name']), o['desc'])
        if k == 'weapon':
            w = next(x for x in WEAPONS if x[0] == o['name'])
            o['gives'] = ['W' + w[1]]
            o['view'] = weapon_view(o['name'], 1)
            o['icon'] = o['view']['icon']   # r25: the picker rows show the game's item art (the map node keeps its glyph)
        elif k == 'extra':
            o['gives'] = EXTRA_GIVES.get(o['name'], [])
            o['view'] = weapon_view(o['name'], 2)
            o['icon'] = o['view']['icon']
        elif k == 'ash':
            ws = SKILL_WEAPONS[o['name']][1]
            o['needs'], o['why'] = ['W' + x for x in ws], f'需要{names(ws)}'
            o['desc'] = card(f'出击时，武器战技改为“{o["name"]}”', [weapons_row(ws)])   # r58: the relic's own wording
            o['view'] = {'role': 3, 'art': o['name'], 'artIcon': GEAR['arts'][o['name']]}
            o['icon'] = o['view']['artIcon']
        elif k == 'sorc':
            o['needs'], o['why'] = ['手杖'], '需要手杖'
            o['desc'] = f'出击时，手杖的魔法改为“{o["name"]}”'
            o['view'] = weapon_view('手杖', 4) | {'art': o['name'], 'artIcon': GEAR['spells'][o['name']]}
            o['icon'] = o['view']['artIcon']
        elif k == 'inc':
            o['desc'] = f'出击时，圣印记的祷告改为“{o["name"]}”'   # r32: no gear needed (she starts with the seal)
            o['view'] = weapon_view('圣印记', 4) | {'art': o['name'], 'artIcon': GEAR['spells'][o['name']]}
            o['icon'] = o['view']['artIcon']
        elif k in ('sorc_school', 'inc_faith') and (g := next(x for x in (SORC_SCHOOLS if k == 'sorc_school' else INC_FAITHS) if x['name'] == o['name'])).get('powerOnly'):
            o.update(icon=g['icon'], start=g['id'], desc=g['desc'])
        elif k == 'lean':
            _i = [x[0] for x in LEAN].index(o['name'])
            o.update(icon=LEAN[_i][1], start=1263247 if o["name"] == '跳跃攻击' else 1263240 + _i, desc=card(LEAN[_i][2], []))
        elif k == 'sorc_school':
            g = next(x for x in SORC_SCHOOLS if x['name'] == o['name'])
            o['icon'] = g['icon']
            o['start'] = g['id']
            o['desc'] = card(f'强化「{o["name"]}」魔法，并提高局内对应手杖与魔法的出现概率', ['学派魔法威力=+15%', f'代表法术={g["rep"]}', '设计=云舒赫'])
        elif k == 'inc_faith':
            g = next(x for x in INC_FAITHS if x['name'] == o['name'])
            o['icon'] = g['icon']
            o['start'] = g['id']
            has_seal = any(34000000 <= w < 35000000 for w in g['catalysts'])
            cat_label = '圣印记' if has_seal else '触媒'
            o['desc'] = card(f'强化「{o["name"]}」祷告，并提高局内对应{cat_label}与祷告的出现概率', ['信仰祷告威力=+15%', f'代表祷告={g["rep"]}', '设计=云舒赫'])
        elif k in CARRY_ICON_NODES:
            o['icon'] = CARRY_ICONS[o['name']]['icon']   # r28: the game's own item icon (scripts/r27_carry_icons.py)
        # r34: in game a pick = a copy of its relic's SpEffect (the NightCurse task's make_prepare.py builds them from
        # data/r34-start-rows.json); the Abyss DLL puts them on the player where the game reads the 「出击时」 effects.
        # r35: weapons and the 手杖's sorcery are not relic effects: the DLL writes them (gearId, see GEAR_RIGHT above).
        # 魔法 no longer uses its relic row: the game puts a 2128 spell on the first catalyst only, which is her seal (祷告).
        if k == 'weapon':
            o['gearId'] = [GEAR_RIGHT, GEAR['weapons'][o['name']]['id']]
        elif k == 'extra':
            o['gearId'] = [GEAR_EXTRA, GEAR['weapons'][o['name']]['id']]
        elif k == 'ash':
            o['gearId'] = [GEAR_ART, SKILL_WEAPONS[o['name']][0]]
        elif k == 'sorc':
            o['gearId'] = [GEAR_MAGIC, RELIC['start'][o['name']]['target']]
        elif k == 'class' and o['name'] in CLASS_ROWS:
            c = CLASS_ROWS[o['name']]
            o['start'] = START_CLASS + len([r for r in PICK_ROWS if r['node'] == 'class'])
            row = {'id': o['start'], 'relic': c['relic'], 'node': 'class', 'name': o['name']}
            if c['mod']:
                row['set'] = {'heroStatusModifier': c['mod']}
                for lv in (0, 1):
                    HERO_STATUS_ROWS.append({'id': c['mod'] + lv, 'src': c['src'] + lv, 'name': f'夜咒 转职「{o["name"]}」',
                                             'set': {f: v[lv] for f, v in c['stats'].items()}})
            PICK_ROWS.append(row)
        if k == 'affix':   # r57: card, icon and the relic row copy (+ its four grade payloads, same offsets)
            sp, o['icon'], what, more = AFFIX[o['name']]
            o['desc'] = card(f'出击时的武器，附加{what}', more)   # r58: the relic's own name
            o['start'] = START_AFFIX + 5 * len([x for x in PICK_ROWS if x['node'] == 'affix'])
            PICK_ROWS.append({'id': o['start'], 'relic': sp, 'node': 'affix', 'name': o['name'], 'payloads': 4})
        if k == 'latent':   # r65: the relic's own wording, the category glyph, a copy of its SpEffect
            i = [w for w, _ in LATENT].index(o['name'])
            o['desc'], o['icon'] = f'通过潜在能力，能比较容易找到{o["name"]}', LATENT[i][1]
            o['start'] = START_LATENT + i
            PICK_ROWS.append({'id': o['start'], 'relic': LATENT_RELICS[i], 'node': 'latent', 'name': o['name']})
        if k in ('ash', 'inc') and o['name'] in RELIC['start']:
            r = RELIC['start'][o['name']]
            o['start'] = START_PICK + len([x for x in PICK_ROWS if x['node'] in ('ash', 'inc')])   # r35: not shifted by 转职
            PICK_ROWS.append({'id': o['start'], 'relic': r['sp'], 'node': k, 'name': o['name']}
                             | ({'magic': r['target'], 'from': r['from']} if 'from' in r else {}))   # 燃火: a copy
        elif k in CARRY_ICON_NODES and o['name'] in RELIC['start']:
            # carried items can be taken up to 3 times: rows START_GOODS + 4 * i + count (1..3), amount x count
            r = RELIC['start'][o['name']]
            if o['name'] in CARRY_V44:   # the 52 older items keep their blocks whatever node they sit in now
                o['start'] = START_GOODS + 4 * CARRY_V44.index(o['name'])
            elif o['name'] in CARRY_FIXED:
                o['start'] = CARRY_FIXED[o['name']]
            else:
                o['start'] = START_GOODS2 + 4 * len([x for x in CARRY_ROWS if x not in CARRY_V44 and x not in CARRY_FIXED])
                assert o['start'] not in CARRY_FIXED.values(), o['name']
            CARRY_ROWS.append(o['name'])
            for c in (1, 2, 3):
                PICK_ROWS.append({'id': o['start'] + c, 'relic': r['sp'], 'node': k, 'name': o['name'], 'count': c,
                                  'amount': r['amount'] * c} | ({'goods': r['target']} if r.get('clone') else {})
                                 | ({'from': r['from']} if 'from' in r else {}))
        if k == 'skill':
            fm, fmore, o['icon'] = FORM_COPY[o['name']]
            o['desc'] = card(fm, fmore)
    if k == 'skill':
        n['desc'] = n['options'][0]['desc']
# r15: each talent its own glyph, cut from the generated sheets (art-icons/sheetN.png, prompts.txt S1..S3 in this order).
# r20: the order is spelled out (nodes were cut); nodes added in r19 carry their own sheet-5 glyph (C500xx).
GLYPH_ORDER = ('trance omen holy press quake vow titan blink swift steady rite chant chorus hymn sea wake bleed spare edge '
               'fervor pact debt thinice quick keen shatter perfect gleam crush splinter awaken retry glassult reborn pierce '
               'sacrifice verdict holybone brand outpour mend spear echo war stand taint psalm relay').split()
assert len(GLYPH_ORDER) == 48
for n in nodes:
    k = n['id'][3:]
    if k in GLYPH_ORDER:
        g = GLYPH_ORDER.index(k)
        n['icon'] = f'C{g // 16 + 1}00{g % 16:02d}'
    elif k == 'shift':   # r27: no glyph of its own yet; the 黄金闪烁 glyph
        g = GLYPH_ORDER.index('blink')
        n['icon'] = f'C{g // 16 + 1}00{g % 16:02d}'
    assert n['branch'] == GE or n['type'] not in ('normal', 'tier', 'key') or n.get('icon'), k
missing = [n['id'] for n in nodes if n['id'][3:] not in COPY]
assert not missing, missing

# r5: 太通用的效果移出树，以后做成通用遗物词条（含原送葬者专属遗物里通用的四条）
TO_RELICS = [
    ('发动绝招时，提升攻击力', '原英雄遗物 7036800'), ('发动绝招后，能再次使用技艺', '原英雄遗物 6500900'),
    ('连击的最后攻击命中时，提升攻击力', '原英雄遗物 7036900'), ('使用祷告将辅助效果附加在自己身上时，提升物理攻击力', '原英雄遗物 7037000'),
    ('连击的最后攻击命中时，恢复少量血量与专注值', '新'), ('自己身上有祷告辅助效果期间，强韧提高', '新'),
    ('祷告命中敌人时，恢复少量专注值', '新'), ('祷告命中敌人时，累积绝招量表', '新'),
    ('造成的出血累积提高', '新'), ('敌人触发出血时，恢复少量血量', '新'), ('敌人触发出血时，周围的敌人也会累积出血', '新'),
]

hero = {'name': '送葬者', 'idea': '四个方向：力信战士（基础，含用祷告强化自己）、感应出血、信仰祷师（专门放祷告，黄金闪烁）、力敏战士；通用效果不进树；基础回归原版，加强拆成节点',
        'ults': [{'name': '不祥一击', 'kind': 'own', 'desc': '从身体取出异形骨头，骨头会迅速移动至目标，贯穿其身体'}],   # r58: the game's caption
        'dirs': [{'name': a, 'desc': card(b, c)} for a, b, c in DIR_INFO],
        'nodes': nodes}

# 合并线：文件由 trees.py 写

# v20: 送葬者 nodes whose marker Core puts on from the tree (OpTree bare SpEffect, kNodeFx ae = -sp) instead of a 7450.. flag
# (common EMEVD 12600000); trees.py adds them to nodeFx, heroes_reg.py makes the marker (9778500 copy, local)
NODE_SP = {'endless': 1262606, 'ease': 1262537}
# v30: 送葬者 nodes that are one of the game's relic lines (kNodeFx ae > 0, Core applies it through RelicCustom like the other
# heroes' relic nodes)
NODE_AE = {'breath': 7037400}
for n in nodes:
    if n['id'][3:] in NODE_SP:
        n['ae'] = -NODE_SP[n['id'][3:]]
    if n['id'][3:] in NODE_AE:
        n['ae'] = NODE_AE[n['id'][3:]]
