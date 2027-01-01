# 十名角色的天赋树。送葬者的转职与通用出击选项定义在 tree_ut.py。
# 输出：data/hero_trees.json（tree_gen.py 读）、data/start-rows.json（出击行，heroes_reg.py 读）、data/weapon-copies.json。
# usage: py -3.11 -I scripts/tree/trees.py
import json
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
W = HERE.parent.parent
YY = W / 'inputs'
sys.path.insert(0, str(HERE))
sys.path.insert(1, str(YY / 'scripts'))
sys.stdout.reconfigure(encoding='utf-8')
import tree_ut as U   # noqa: E402  (送葬者; card(), weapon_view(), GEAR, RELIC, KIT_*, carry lists)
import tree_v11_content as tc   # noqa: E402  (hero names, 技艺／能力 names)
from icon_pick import sprite   # noqa: E402

SK, UL, AB, GE = U.SK, U.UL, U.AB, U.GE
OLD = json.loads((YY / 'scripts/hero_trees_v12.json').read_text(encoding='utf-8'))
NR = YY
FMG = json.loads((YY / 'data/nr-zhocn-item-fmg.json').read_text(encoding='utf-8'))


def member(*names):
    out = {}
    for m in FMG['Members']:
        if m['MemberName'] in names:
            out |= {r['RowId']: r['Text'] for r in m['Rows'] if r.get('Text')}
    return out


WN = member('WeaponName.fmg', 'WeaponName_dlc01.fmg')
AN = member('ArtsName.fmg', 'ArtsName_dlc01.fmg')
WEP = {r['id']: r['cells'] for r in map(json.loads, (NR / 'EquipParamWeapon.jsonl').open(encoding='utf-8'))}
SHIELDS = (65, 67, 69)
# v32: ported weapons (仕女剑) are not in the vanilla catalog / FMG: their rows from t5 and our item_dlc01 (data/v32-gear.json);
# their icons are the package's own (build_yy_icons.py EXTRA, exported from the menu tpf), not in the vanilla atlases
PORTED = {int(k): v for k, v in U.V32['wep'].items()}
WEP.update(PORTED)
WN.update({int(k): v for k, v in U.V32['wn'].items()})
AN.update({int(k): v for k, v in U.V32['an'].items()})


def gear(wid):   # r25_gear_view.py: what the game's item preview shows for weapon wid
    c = WEP[wid]
    if wid not in PORTED and not (W / f'data/icons-extra/MENU_ItemIcon_{c["iconId"]:05d}.png').exists():   # cut from the menu, as the pots' art
        sprite(f'ItemIcon_{c["iconId"]:05d}')   # KeyError if the atlases lack it
    atk = sum(round(c[k] * (0.75 if wid in PORTED else 1)) for k in ('attackBasePhysics', 'attackBaseMagic', 'attackBaseFire', 'attackBaseThunder', 'attackBaseDark'))   # a ported weapon's copy is x0.75 (the card said 100 for 轻大剑, the copy has 75)
    if c['enableMagic']:
        stat, atk = '魔法加成', 100
    elif c['enableMiracle']:
        stat, atk = '祷告加成', 100
    elif c['wepType'] in SHIELDS:
        stat, atk = '防御强度', c['staminaGuardDef']
    else:
        stat = '攻击'
    status = '、'.join({105: '出血', 106: '中毒', 107: '冻伤', 108: '猩红腐败'}[v // 1000] for v in
                      (c.get(k, -1) for k in ('spEffectBehaviorId0', 'spEffectBehaviorId1', 'spEffectBehaviorId2'))
                      if v != -1 and v // 1000 in (105, 106, 107, 108))
    aid = c['swordArtsParamId']
    return {'id': wid, 'name': WN[wid], 'icon': f'I{c["iconId"]:05d}', 'stat': stat, 'atk': atk, 'status': status,
            'rarity': 0 if wid in PORTED else c['rarity'],   # v32: its copy is rarity 0 (heroes_reg.py)
            'art': None if aid in (-1, 10) else AN.get(aid)}


# ---------------------------------------------------------------- 战技: ER's ashes of war (+ the relic ones, + v32's six), every category
# v32: the categories = where the game's drop tables roll the skill (+ the relic skills' own types), tree_ut V32 (data/v32-gear.json)
COMPAT = {s: (v['id'], U.V32['compat'][s]) for s, v in U._COMPAT.items()}
for a in U.RELIC['arts']:
    COMPAT[a['name']] = (a['id'], U.V32['compat'][a['name']])
for nm, a in U.V32['arts'].items():
    COMPAT[nm] = (a['id'], U.V32['compat'][nm])
# it lands last in h2_ash (keep_order), gearId only like v32's six (the relic 7124700's 2105 row is not copied).
for x in U.RELIC['dropArts']:
    COMPAT.pop(x, None)
ASH_1128 = ('箭雨',)
ART_ICON = dict(U.GEAR['arts'])
START_OF = {(r['node'], r['name']): r['id'] for r in U.PICK_ROWS if 'count' not in r}   # 送葬者's rows, shared
CARRY_START = {o['name']: o['start'] for n in U.nodes for o in n.get('options') or [] if n['id'][3:] in U.CARRY_ICON_NODES}

# ---------------------------------------------------------------- weapons
# the plain (rarity 0, uninfused, not a hero's) weapon of each category, first in the game's own sort order (r25 rule);
# scan of the merged regulation. 送葬者's hero copies are shared (12600000..12680000).
PLAIN = {'直剑': 2000000, '大剑': 3000000, '特大剑': 4040000, '曲剑': 7140000, '大曲剑': 8020000, '刀': 9000000,
         '刺剑': 5020000, '重刺剑': 6020000, '短剑': 1000000, '连枷': 13010000, '矛': 16000000, '拳套': 21100000,
         '钩爪': 22000000, '短弓': 40000000, '大弓': 42040000, '弩': 43000000, '大槌': 12000000, '大斧': 15000000,
         '手杖': 33000000, '圣印记': 34000000, '大盾': 32300000, '小盾': 30030000,
         '巨剑': 4000000,
         '反手剑': 6450000,   # the ported 6450000 (wepType 92), like 轻大剑
         '轻大剑': 67500000, '特大武器': 23040000,   # v32: 仕女剑 (rarity 1, its copy 0), 斗士大斧
         '太阳纹盾': 31330000}   # sun1123: 熨斗形盾's numbers, the ERTE 太阳纹盾's model and icon (tree_ut SUN)
# sun1123: 直剑 was 2010000 (短剑) here, while the 直剑 copy 12610000 (NightCurse v60, shared with 送葬者) is 长剑 2000000's: the
# other heroes' card said 渡夜者的短剑／踢击. Both sun picks show the shared view (tree_ut SUN: name, model's art, icon).
CAT = {'巨剑': '特大剑', '短弓': '弓', '传火大剑': '大剑', '猎龙枪': '戟'}   # an option's weapon category when it differs from its name
# starter weapon skin swaps (free, identical stats/art to the hero's own starter weapon)
SKIN_WEAPONS = {
    '传火大剑': {'id': 3760000, 'source': 3750000, 'icon': 'I64001', 'name': '传火大剑'},
    '猎龙枪': {'id': 18760000, 'source': 18750000, 'icon': 'I64002', 'name': '猎龙枪'},
}
HERO_COPY = dict(U.HERO_COPIES)            # 初始武器: hero flag (武器附加 lands on it)
# v32: fixed ids after the last copy (12850000), so the copies numbered in pool order keep theirs; added to NEW_COPIES at the end
FIXED_COPY = {'轻大剑': 12860000, '特大武器': 12870000, '反手剑': 12890000, '巨剑': 12910000}   # 反手剑 (12880000 = 太阳纹盾)
HERO_COPY.update(FIXED_COPY)
EXTRA_COPY = dict(U.EXTRA_COPIES)          # 额外初始武器: no hero flag
EXTRA_FIXED = {'大弓': 12900000}            # 弩／短弓／大弓 for every hero; 弩 12720000 and 短弓 12840000 were there
EXTRA_COPY.update(EXTRA_FIXED)
NEXT_COPY = [12690000]
NEW_COPIES = []


def copy_of(opt, extra):
    table = EXTRA_COPY if extra else HERO_COPY
    if opt not in table:
        table[opt] = NEXT_COPY[0]
        NEXT_COPY[0] += 10000
        NEW_COPIES.append({'id': table[opt], 'source': PLAIN[opt], 'hero': not extra, 'opt': opt, 'name': copy_name(opt)})
    return table[opt]


def opt_view(opt, role):   # sun1123: the sun picks' view is tree_ut's (their art / icon differ from the source weapon's)
    return U.weapon_view(opt, role) if opt in U.SUN else weapon_view(PLAIN[opt], role, copy_name(opt))


def weapon_view(src, role, name):   # the preview of a copy = its source weapon's, under the copy's name
    w = gear(src)
    art = w['art'] or ''
    return {'role': role, 'name': name, 'icon': w['icon'], 'stat': w['stat'], 'atk': w['atk'], 'status': w['status'],
            'rarity': w['rarity'], 'art': art, 'artIcon': ART_ICON.get(art, '')}


def copy_name(opt):
    return U.COPY_NAMES.get(opt) or '渡夜者的' + WN[PLAIN[opt]]


# the copies numbered so far, pinned (their ids are in game and in saves; numbering by who asks first would shift them)
for _o, _x, _i in [('大曲剑', False, 12690000), ('矛', False, 12700000), ('连枷', False, 12710000), ('弩', True, 12720000), ('圣印记', True, 12730000), ('短弓', False, 12740000), ('大弓', False, 12750000), ('弩', False, 12760000), ('短剑', True, 12770000), ('小盾', True, 12780000), ('刺剑', False, 12790000), ('刀', False, 12800000), ('钩爪', False, 12810000), ('拳套', False, 12820000), ('短剑', False, 12830000), ('短弓', True, 12840000), ('重刺剑', False, 12850000)]:
    (EXTRA_COPY if _x else HERO_COPY)[_o] = _i
    NEW_COPIES.append({'id': _i, 'source': PLAIN[_o], 'hero': not _x, 'opt': _o, 'name': copy_name(_o)})
NEXT_COPY[0] = None   # a new copy needs a fixed id (FIXED_COPY, EXTRA_FIXED)


# ---------------------------------------------------------------- 转职 (DESIGN-r2 r2c/r2d: the hero's two stat relics + two new)
STATS = ['statVigor', 'statMind', 'statEndurance', 'statStrength', 'statDexterity', 'statIntelligence', 'statFaith', 'statArcane']
SHORT = dict(zip(STATS, ['生命力', '集中力', '耐力', '力气', '灵巧', '智力', '信仰', '感应']))
V, MI, EN, ST, DX, IN, FA, AR = STATS
HSP = {r['id']: {c['internalName']: c['value'] for c in r['cells']}
       for r in json.loads((W / 'data/inv/hero-status.json').read_text(encoding='utf-8-sig'))['rows']}
OWN_SP = {0: (7640000, 7640100), 1: (7641000, 7641100), 2: (7642000, 7642100), 3: (7643000, 7643100), 4: (7644000, 7644100),
          5: (7645000, 7645100), 6: (7646000, 7646100), 7: (7647000, 7647100), 8: (7647200, 7647300)}
OWN_MOD = {h: (300000 + 1000 * h, 300100 + 1000 * h) for h in range(9)}   # heroStatusModifier of those rows (Lv1 row, +1 = Lv12)
OWN_NAME = {0: ('集中', '智信'), 1: ('力敏', '集信'), 2: ('感应', '生力'), 3: ('生力', '集信'), 4: ('集智', '感应'),
            5: ('生耐', '力气'), 6: ('敏捷', '智信'), 7: ('生耐', '感敏'), 8: ('集中', '耐敏')}
# (Lv1, Lv12) per stat, each from a vanilla stat relic row (DESIGN-r2 table, rows in brackets there)
# (306000); 感敏 = 灵 +12 感 +9 (307100) 耐 +5 (305000) 力 -7 (300100)
NEW = {0: {'力敏': {ST: (1, 9), DX: (2, 19), IN: (-1, -10), FA: (-1, -10)}, '感敏': {DX: (1, 12), AR: (1, 9), EN: (1, 5), ST: (-1, -7)}},
       1: {'力气': {ST: (2, 25), DX: (-2, -13)}, '感应': {AR: (2, 17), MI: (1, 8), V: (-1, -8)}},
       2: {'智力': {IN: (1, 15), MI: (1, 10), DX: (-1, -9)}, '信仰': {FA: (2, 13), MI: (1, 10), DX: (-1, -9)}},
       3: {'敏捷': {DX: (2, 19), EN: (1, 6), IN: (-1, -10)}, '感应': {AR: (2, 17), EN: (1, 5), IN: (-1, -5)}},
       4: {'信仰': {FA: (2, 17), MI: (1, 10), ST: (-2, -15)}, '敏捷': {DX: (2, 19), ST: (-1, -7)}},
       5: {'智信': {ST: (-1, -7), DX: (-1, -5), IN: (1, 15), FA: (1, 15)}, '感敏': {DX: (1, 12), AR: (1, 9), EN: (1, 5), FA: (-1, -10)}},
       6: {'感应': {AR: (2, 17), IN: (-1, -10)}, '力气': {ST: (2, 25), EN: (1, 5), FA: (-1, -10)}},
       7: {'力气': {ST: (2, 20), EN: (1, 5), DX: (-2, -13)}, '敏捷': {DX: (2, 19), EN: (1, 6), AR: (-2, -13)}},
       8: {'智力': {IN: (2, 35), MI: (1, 9), AR: (-5, -20)}, '信仰': {FA: (2, 17), MI: (1, 8), AR: (-2, -13)}}}
CLASS_BAND = 1262400   # hero h's 转职 rows: CLASS_BAND + 10 h + k (k 0..3; 4..7 kept for 玛莲妮亚's)


def class_text(d):   # d: stat -> Lv12 delta
    up = '、'.join(SHORT[s] for s in STATS if d.get(s, 0) > 0)
    dn = '、'.join(SHORT[s] for s in STATS if d.get(s, 0) < 0)
    return f'提升{up}' + (f'，但降低{dn}' if dn else '')


# ---------------------------------------------------------------- the heroes
# own: (option name, weapon id, category); 复仇者's 咒爪 is a 拳套 in the game (wepType 35), so her 「可换 拳套」 became 钩爪.
SPEC = {
    0: {'own': ('大剑', 3750000, '大剑'), 'pool': ['直剑', '特大剑', '大曲剑', '矛', '连枷', '轻大剑', '传火大剑', '反手剑', '特大武器', '巨剑'], 'extra': ['弩', '大盾', '太阳纹盾', '短弓', '大弓']},   # 传火大剑, 反手剑／特大武器 appended (saved picks = indexes)
    1: {'own': ('戟', 18750000, '戟'), 'pool': ['矛', '大剑', '大槌', '大斧', '直剑', '猎龙枪', '巨剑'], 'extra': ['圣印记', '弩', '太阳纹盾', '短弓', '大弓']},   # 猎龙枪 appended (saved picks = indexes)
    2: {'own': ('弓', 41750000, '弓'), 'pool': ['短弓', '大弓', '弩', '轻大剑', '直剑', '反手剑', '巨剑'], 'extra': ['短剑', '小盾', '太阳纹盾', '弩', '短弓', '大弓']},   # 反手剑 appended
    3: {'own': ('短剑', 1750000, '短剑'), 'pool': ['刺剑', '曲剑', '刀', '钩爪', '轻大剑', '直剑', '巨剑'], 'extra': ['手杖', '小盾', '太阳纹盾', '圣印记', '弩', '短弓', '大弓']},   # 圣印记 appended (saved picks = indexes)
    4: {'own': ('无赖的大斧', 23750000, '特大武器'), 'pool': ['大槌', '大斧', '特大剑', '拳套', '直剑', '巨剑'], 'extra': ['大盾', '太阳纹盾', '手杖', '圣印记', '弩', '短弓', '大弓']},   # r3: 手杖／圣印记 appended (saved picks = indexes)
    5: {'own': ('咒爪', 21750000, '拳套'), 'pool': ['钩爪', '短剑', '刺剑', '轻大剑', '特大武器', '直剑', '巨剑'], 'extra': ['手杖', '小盾', '太阳纹盾', '弩', '短弓', '大弓'], 'seal': True},
    6: {'own': ('手杖', 33750000, '手杖'), 'pool': ['短剑', '刺剑', '直剑', '巨剑'], 'extra': ['圣印记', '小盾', '太阳纹盾', '短弓', '弩', '大弓']},   # 短弓 appended
    7: {'own': ('刀', 9750000, '刀'), 'pool': ['曲剑', '大曲剑', '直剑', '巨剑'], 'extra': ['短弓', '小盾', '太阳纹盾', '弩', '大弓']},
    8: {'own': ('刺剑', 5750000, '刺剑'), 'pool': ['重刺剑', '直剑', '短剑', '巨剑'], 'extra': ['手杖', '圣印记', '太阳纹盾', '弩', '短弓', '大弓']},
}
# 无赖's own is a 特大武器 named 大斧: its option keeps the weapon's name (the pool's 大斧 = the 大斧 category)
OPT_NAME = {(4, '大斧'): '大斧'}

# ---------------------------------------------------------------- 「遗」 nodes (DESIGN-r2 per hero; a node = the hero relic's
# AttachEffect, its 改# part stays in the base until step 3). A 6th item: {'under': node id, 'sp': SpEffect, 'text': .., 'more': ..}
# - 'sp' = no relic line, the node puts that SpEffect on itself (Core, OpTree raw entry; kNodeFx ae = -sp).
# 铁之眼 淬毒匕首 = 7500200 itself (HKS IroneyePassiveUpdate no longer keeps it on), 毒爆毒箭 (6500200) under it.
# chain, c0000.hks WylderRopeOn); 火焰追斩 keeps 7020000 (vanilla needs it too, plus a 大剑) and says what ours does.
# 铁之眼 split: 毒矢 = marker 1262519 (c0000.hks IroneyePassiveUpdate puts on the plain charged ult poison 7034601);
# 致命洞察 = 70951 itself (HKS no longer keeps it on); 70952 绝招后准备技艺 left the base (a general relic).
RELIC_TEXT = {}
for ln in ((YY / 'hero-relic-lines.md')
           .read_text(encoding='utf-8').splitlines()):
    m = re.match(r'- (\d+) \| 【[^】]+】(.*?) \| .*?\| sp=[^|]*\| ?(.*)$', ln)
    if m:
        RELIC_TEXT[int(m.group(1))] = (m.group(2).replace('\u3000', ''), m.group(3).strip())
# every node words itself like 送葬者's
# (main sentence + key=value lines, numbers read back from the t5 SpEffect rows) and has its own glyph (data/icons-r66, C8xxxx).
# 追踪者 自动袭击桩 = marker 1262520 (c0000.hks WylderAutoStakeUpdate: 第六感 700600 -> 700601 puts emitter 1262521 on, the charged
# 袭击桩 30900000). 女爵: 长幕 = marker 1262522 (c0000.hks FiaV1Tick: the caster's Finale also fires bullet 1262525, which marks
# everyone it reaches with 1262526 for 25 s: 专注值 regen 70901, and 隐身 703500 (now 15 s, vanilla) runs on as 1262527 to 25 s);
# 连演 = marker 1262523 (the Finale's +2 技艺 70903／70904 needs it); (v6: 轻步 dropped: a00 27240～27243 are the 送葬者's trance step, not hers.)
# v6 守护者 (DESIGN-r2 守护者, base = vanilla): 暴风 1262528 (whirlwind -> private a686 clips with private judges, heroes_reg.py /
# guardian_tae.py), 钢铁步伐 1262529 (high-guard steps -> a686), 重落 1262530 (ult damage x1.2 + the 25 gauge refund), 风之领域 1262531
# (HKS field pulse + hold field), 万兵防反 1262532 (HKS counter categories), 双戟 1262533 (HKS 15000085), 迅击 (v15 迅戟) 1262534 (halberd a687:
# not in the inventory, faster halberd swings and counter). 钢铁反击 / 长风 / 戟风 / 守护之愈 keep their 改# halves in the relic.
# line (7033200 / 7270100), so with the relic also on Core put the one SpEffect on once (+1, not +2). Now each puts its own copy
# (1262607 / 1262608, heroes_reg.py COUNT_COPIES: spCategory 0, saveCategory -1); additionalCharacterSkillUse adds up.
NODES = {   # (id, branch, name, AttachEffect, cost, {icon, text, more, sp, under})
    0: [('fire', SK, '火焰追斩', 7020000, 3, {'icon': 'C81000', 'text': '钩爪射击后按轻攻击，使出缠绕火焰的追斩，并放出炎击',
                                           'more': ['武器=不限', '追斩后 20秒内，{火}火属性攻击力=+20', '武器已附魔时=不加火属性']}),
        ('toss', SK, '深渊投掷', 0, 1, {'sp': 1267020, 'icon': 'C81021', 'text': '钩爪射击拉近倒地的我方人物后按重攻击，以武器刺起并甩出，落地时引发爆炸；未能救起时会弹回身前', 'more': ['爆炸范围=4米', '爆炸伤害=250%', '刺中时=救援 +15，两次', '落地时=救援 +60', '爆炸范围内其他倒地的我方人物=救援 +30', '对方连按攻击=救援 +3，至多 +30', '对方被救起时=血量恢复 30%，攻击力 +20%，10秒', '受到的伤害=-90%']}),
        ('flip', SK, '连翻重斩', 0, 3, {'sp': 1267001, 'icon': 'C80107', 'text': '钩爪射击后按重攻击，跃起翻身重斩，可连续使出三次', 'more': ['武器=不限', '视为=跳跃攻击', '三次伤害=90%／100%／110%', '落地时向四周放出冲击波', '冲击波范围=3.5米／4米／5米']}),
        ('rope', SK, '掠空钩索', 0, 0, {'sp': 1262518, 'icon': 'C81001', 'text': '钩中墙面时沿墙上拉，脱钩保留惯性',
                                  'more': ['空中出钩不会因下落中断', '每次出钩可在空中跳一次', '墙拉中可再次出钩']}),
        ('count', SK, '双生钩爪', 7033200, 1, {'sp': 1262607, 'icon': 'C81008', 'text': '增加技艺的使用次数', 'more': ['使用次数=+1']}),
        ('hunt', SK, '猎手之勇', 7033501, 1, {'icon': 'C81002', 'text': '使用钩爪后提升攻击力，可叠加',
                                           'more': ['攻击力=每次 +5%', '有效时间=10秒']}),
        ('bleed', SK, '荆棘铁钩', 6500000, 1, {'icon': 'C81003', 'text': '钩爪命中时，累积出血', 'more': ['{血}出血累积=60']}),
        ('skyhunt', SK, '凌空猎击', 0, 2, {'sp': 8974060, 'icon': 'C80107', 'text': '使用钩爪后，下一次跳跃攻击不消耗精力，且伤害提升；命中时缩短技艺冷却并累积绝招量表', 'more': ['有效时间=4秒', '跳跃攻击伤害=+20%', '技艺冷却=-3秒', '绝招量表=+4%', '冷却时间=6秒']}),
        ('ease', SK, '游刃有余', 0, 2, {'sp': 1262536, 'icon': 'C89015', 'text': '使用技艺后，减少精力消耗并提升精力恢复速度',
                                 'more': ['精力消耗=-30%', '精力恢复速度=+10', '有效时间=9秒']}),
        ('wild', UL, '余烬延烧', 7010500, 1, {'icon': 'C81004', 'text': '发动绝招时燃起火焰，向周围蔓延',
                                         'more': ['火焰=12道，持续 10秒']}),
        ('wolf', UL, '狼袭', 0, 3, {'sp': 1267000, 'icon': 'C81020', 'text': '发动绝招后的15秒内，下一次技艺变为狼袭，落地时引发爆炸', 'more': ['动作不会被打断', '不消耗技艺次数', '受到的伤害=-45%', '爆炸范围=10米', '光球=14个，追踪敌人', '死线轰击=可触发', '可接续=火焰追斩、连翻重斩']}),
        ('wolfhold', UL, '伏狼', 0, 0, {'sp': 1267015, 'under': 'wolf', 'icon': 'C88009', 'text': '长按技艺施展狼袭，点按仍为钩爪射击', 'more': ['长按时间=0.3秒']}),
        ('stake', UL, '背水桩击', 7033300, 1, {'icon': 'C81005', 'text': '发动绝招后提升攻击力与精力上限，但降低减伤率',
                                            'more': ['攻击力=+20%', '精力上限=+20%', '受到的伤害=+20%', '有效时间=40秒']}),
        ('stakebreak', UL, '破衡重桩', 0, 1, {'sp': 1264106, 'icon': 'C80111', 'text': '以袭击桩柱使敌人失去平衡时，累积绝招量表并缩短技艺冷却', 'more': ['绝招量表=+20%', '技艺冷却=-3秒', '冷却时间=15秒']}),
        ('rally', AB, '绝境反扑', 7032501, 1, {'icon': 'C81006', 'text': '第六感发动后，提升攻击力',
                                            'more': ['攻击力=+25%', '有效时间=20秒']}),
        ('gauge', AB, '第六感充能', 7032400, 1, {'icon': 'C81007', 'text': '第六感发动时，累积绝招量表',
                                               'more': ['绝招量表=+18%']}),
        ('stakeauto', AB, '死线轰击', 0, 2, {'sp': 1262520, 'icon': 'C81009', 'text': '第六感发动时，自动打出一次袭击桩',
                                          'more': ['威力=同长按的袭击桩', '爆炸范围=4.5米']}),
        ('senseback', AB, '绝处逢生', 0, 2, {'sp': 1264107, 'icon': 'C80012', 'text': '绝招命中时，重新恢复第六感', 'more': ['冷却时间=180秒', '死线轰击=不触发']})],
    # no 技艺 forms; five 技艺 entries; 重落 cut (pure number); new 推风／风爆／圣风／翼风／展翼救援／不灭之翼／承击
    # (markers 1262609..1262615). 'dir' = the direction the node belongs to (HERO_DIRS).
    # 生成一个临时气流，持续10」): 回春之风 = the whirlwind heals allies inside it (1262616, 2 pts); new 庇护 (1262617)／挑衅 (1262618)／
    # 升风 (1262619, 大嘴's updraft without its lightning).
    1: [('mend', UL, '守护之愈', 7012000, 1, {'icon': 'C83013', 'text': '绝招发动期间，缓慢恢复周围我方人物的血量',
                                           'more': ['血量恢复=每秒 10% +20']}),
        ('updraft', UL, '灵魂气流', 0, 2, {'sp': 1262619, 'under': 'mend', 'icon': 'C80102', 'text': '发动绝招时，在落地处形成上升气流',
                                     'more': ['气流中跳跃=跃上高空', '有效时间=10秒']}),
        ('wall', UL, '白翼坚壁', 7011401, 2, {'under': 'mend', 'icon': 'C83014', 'dir': '钢铁守卫、圣风守望', 'text': '发动绝招时，提升自己与周围我方人物的减伤率',
                                       'more': ['受到的伤害=-90%，挨一次打后消失', '有效时间=60秒',
                                                '之后=受到的伤害 -20%，30秒', '范围=15米']}),
        # 技艺 60100000 = 150 physical, no stat scaling, ×1.00→×1.98 by level; 绝招 60120000 = 110, STR 54 / DEX 44, ×1.00→×1.42),
        # so the cards show Lv1～Lv15 attack power with the hero's own stats (技艺 150～297, 绝招 125～358)
        ('wingwind', UL, '坠落风暴', 0, 2, {'sp': 1262612, 'under': 'mend', 'icon': 'C80003', 'dir': '风暴战士', 'text': '俯冲落地时卷起旋风，吸附周围的敌人',
                                      'more': ['旋风伤害=100～287，5米']}),
        # v15: the hit and the whirlwind ride the hold loop's TAE (weapon attack power), so both happen while the field is held
        ('field', UL, '风之领域', 0, 3, {'sp': 1262531, 'under': 'mend', 'icon': 'C83015', 'dir': '风暴战士、钢铁守卫',
                                       'text': '长按绝招展开旋风领域，伤害周围敌人',
                                       'more': ['领域伤害=19～54，每秒一次，15米', '旋风=100～287，每 1.5秒一次，5米，失衡力加倍',
                                                '有效时间=最长 12秒']}),
        ('holy', SK, '黄金圣风', 0, 2, {'sp': 1262611, 'icon': 'C80002', 'dir': '圣风守望', 'text': '技艺的旋风变为圣属性伤害'}),
        ('push', SK, '风暴奔袭', 0, 3, {'sp': 1262609, 'icon': 'C80000', 'dir': '风暴战士、钢铁守卫', 'text': '蓄力旋风化作龙卷风向前推进',
                                  'more': ['推进=约 12米，追向锁定的敌人', '有不息旋风时=在终点停留 7秒']}),
        ('burst', SK, '风涡爆散', 0, 2, {'sp': 1262610, 'under': 'push', 'icon': 'C80001', 'dir': '钢铁守卫', 'text': '旋风结束时爆开，吹倒周围的敌人',
                                   'more': ['爆开伤害=150～297，5米']}),
        # g8: a marker (1262678); c0000.hks puts 长风's 0.1 s root on itself (1262679) so 推风 can hold it off for a charged throw
        ('long', SK, '不息旋风', 0, 2, {'sp': 1262678, 'icon': 'C83008', 'text': '延长技艺的有效时间',
                                       'more': ['有效时间=未蓄力 4秒，蓄力 7秒', '追加伤害=22～45，每 0.5秒一次',
                                                '追加范围=3米 → 4米，蓄力 4米 → 5米']}),
        ('heal', SK, '恩惠之风', 0, 2, {'sp': 1262616, 'under': 'long', 'icon': 'C80103', 'dir': '圣风守望', 'text': '旋风中的我方人物持续恢复血量',
                                     'more': ['血量恢复=每秒 5%']}),
        ('ward', SK, '风暴障壁', 6500100, 2, {'under': 'heal', 'icon': 'C83010', 'dir': '圣风守望', 'text': '发动技艺时，提升周围我方人物的减伤率',
                                           'more': ['受到的伤害=-18%', '有效时间=30秒', '范围=8米']}),
        ('taunt', SK, '守卫战吼', 0, 2, {'sp': 1262618, 'icon': 'C80101', 'dir': '钢铁守卫', 'text': '发动技艺后，吸引敌人攻击自己，并提升减伤率',
                                   'more': ['受到的伤害=-20%', '有效时间=10秒']}),
        ('storm', SK, '暴风', 0, 3, {'sp': 1262528, 'icon': 'C83007', 'dir': '风暴战士', 'text': '强化技艺的旋风',
                                    'more': ['旋风伤害=+35%', '旋风范围=3.5米 → 4米，蓄力 4.5米 → 5米', '动作速度=+15%',
                                             '蓄力期间=不易被打断，受到的伤害 -20%']}),
        ('gale', SK, '烈风', 0, 2, {'sp': 1262553, 'under': 'storm', 'icon': 'C88000', 'dir': '风暴战士', 'text': '大幅提升蓄力旋风的伤害，但打完耗尽精力',
                                   'more': ['蓄力旋风伤害=+35% → +150%']}),
        ('breeze', SK, '回气', 0, 1, {'sp': 1262554, 'under': 'storm', 'icon': 'C88001', 'dir': '风暴战士', 'text': '未蓄力的旋风打完后，恢复全部精力'}),
        # c0000.hks GuardianG9AllIn follows the stamina while charging and keeps that tier (1262727..1262766, tag 246) for the throw
        ('allin', SK, '孤注', 0, 2, {'sp': 1262726, 'under': 'gale', 'icon': 'C88007', 'dir': '风暴战士', 'text': '蓄力旋风按耗尽的精力提升伤害',
                                   'more': ['伤害=每 10点精力 +3%']}),
        # 2036 events too (guardian_tae.py), so the whirlwind takes the weapon's attack power
        ('halberd', SK, '风暴重击', 7011600, 2, {'icon': 'C83011', 'dir': '风暴战士', 'text': '蓄力重攻击蓄满时，引发旋风',
                                          'more': ['武器=戟、矛、大矛、大剑、大槌、大斧', '旋风伤害=武器 60%，3米']}),
        ('step', AB, '钢铁步伐', 0, 2, {'sp': 1262529, 'icon': 'C84000', 'dir': '钢铁守卫', 'text': '强化钢铁防御的步移',
                                      'more': ['侧移、后撤速度=+40%', '前冲=放出攻击波，并以盾撞击', '攻击波=物理 33']}),
        ('counter', AB, '钢铁反击', 7033400, 3, {'under': 'step', 'icon': 'C84001', 'dir': '钢铁守卫', 'text': '防御成功时形成冲击波；钢铁防御时追加强波',
                                              'more': ['冲击波=物理 35', '强波=物理 115', '举盾时更容易成为敌人的目标']}),
        ('brace', AB, '铁壁充能', 0, 1, {'sp': 1262615, 'under': 'step', 'icon': 'C80006', 'dir': '钢铁守卫', 'text': '以钢铁防御挡下攻击时，累积绝招量表',
                                   'more': ['绝招量表=每次 +1.5%']}),
        ('shelter', AB, '白翼庇佑', 0, 3, {'sp': 1262617, 'icon': 'C80100', 'dir': '钢铁守卫、圣风守望', 'text': '钢铁防御时，提升周围我方人物的减伤率',
                                     'more': ['受到的伤害=-25%', '范围=6米']}),
        ('dual', AB, '双翼连击', 0, 2, {'sp': 1262533, 'icon': 'C84003', 'dir': '风暴战士', 'text': '双持同类武器攻击时提升防御，连击收尾放出旋风',
                                  'more': ['武器=戟、矛、大矛、大剑、大槌、大斧', '受到的伤害=-15%，强韧度 +20%',
                                           '收尾旋风=武器 50%，4米', '双持戟=攻击波 物理 33，收尾旋风 物理 20']}),
        ('arms', AB, '重兵防反', 0, 1, {'sp': 1262532, 'icon': 'C84002', 'text': '更多武器能使用蓄力防反',
                                      'more': ['可用武器：大剑、特大剑、大曲剑、大斧、大槌、特大武器、矛、大矛、重刺剑']}),   # v17 card_fit
        # c0000.hks GuardianSwiftTick sets 1.15; the halberd keeps its own FIA speed
        ('swift', AB, '迅击', 0, 3, {'sp': 1262534, 'type': 'normal', 'icon': 'C82015', 'dir': '风暴战士', 'text': '加快攻击动作',
                                   'more': ['武器=戟、矛、大矛、大剑、大槌、大斧', '攻击速度=+15%；戟 +10%～80%', '双持时=不加速',   # v17
                                            '戟的蓄力防反=起手无敌，不易被打断']})],

    2: [('poison', SK, '淬毒匕首', 0, 1, {'sp': 7500200, 'icon': 'C81010', 'text': '技艺附加毒，对中毒的敌人引发毒爆',
                                       'more': ['{毒}毒积累=70', '毒爆伤害=敌人最大血量 0.25% +250']}),
        ('burst', SK, '宿灵毒矢', 6500200, 3, {'under': 'poison', 'icon': 'C81011', 'text': '技艺引发毒爆时，放出追踪敌人的毒箭',
                                            'more': ['毒箭=3支', '物理伤害=130']}),
        ('count', SK, '双生毒牙', 7270100, 1, {'sp': 1262608, 'icon': 'C82003', 'text': '增加技艺的使用次数', 'more': ['使用次数=+1']}),
        ('mark', SK, '深蚀烙印', 7280000, 1, {'icon': 'C81012', 'text': '延长弱点显露的时间'}),
        ('lurk', SK, '蛰伏', 7037201, 1, {'icon': 'C81013', 'text': '技艺冷却变长；近战攻击力随时间提升，受到伤害后重置',
                                       'more': ['攻击力=每 10秒 +3%', '最多叠加=10层', '技艺冷却时间=×1.5']}),
        ('ease', SK, '游刃有余', 0, 2, {'sp': 1262536, 'icon': 'C89015', 'text': '使用技艺后，减少精力消耗并提升精力恢复速度',
                                 'more': ['精力消耗=-30%', '精力恢复速度=+10', '有效时间=9秒']}),
        ('venom', UL, '剧毒大箭', 0, 1, {'sp': 1262519, 'icon': 'C81014', 'text': '蓄力发动的绝招附加毒',
                                   'more': ['{毒}毒积累=300']}),
        ('triple', UL, '三重射击', 7034600, 3, {'icon': 'C81015', 'text': '蓄力发动绝招时，变为三重射击',
                                             'more': ['{毒}毒积累=每支 300', '同一目标连中时伤害=100%／70%／49%']}),
        ('thrust', UL, '贯穿利矢', 7034700, 1, {'icon': 'C82000', 'text': '发动绝招后，强化突刺反击',
                                             'more': ['突刺反击攻击力=+20%', '有效时间=30秒']}),
        ('crit', AB, '致命洞察', 0, 1, {'sp': 70951, 'icon': 'C82001', 'text': '提升致命一击的伤害', 'more': ['致命一击伤害=+20%']}),
        ('eye', AB, '猎人之眼', 7280101, 1, {'icon': 'C82002', 'text': '打倒敌人时，永久提升自己与我方人物的观察力',
                                          'more': ['道具掉落率=每打倒一个 +1%']})],
    3: [('chain', SK, '连击重演', 7010700, 1, {'icon': 'C82004', 'text': '连击的最后一击命中时，对周围敌人重演最近的动作',
                                            'more': ['武器=短剑、刺剑、曲剑、刀、钩爪', '重演伤害=40%', '重演范围=15米']}),
        ('blade', SK, '重演之刃', 7290000, 1, {'icon': 'C82005', 'text': '提升技艺造成的伤害', 'more': ['重演伤害=60%', '重演范围=15米']}),
        ('phantom', SK, '蜃景幻步', 6500300, 1, {'icon': 'C82006', 'text': '发动技艺时，进入短暂无敌状态', 'more': ['无敌时间=0.4秒']}),
        ('stagger', SK, '动摇之幕', 7033101, 1, {'icon': 'C82007', 'text': '发动技艺时，使敌人更容易失去平衡',
                                          'more': ['造成的失衡力=+30%', '有效时间=6秒', '范围=15米']}),
        ('ease', SK, '游刃有余', 0, 2, {'sp': 1262536, 'icon': 'C89015', 'text': '使用技艺后，减少精力消耗并提升精力恢复速度',
                                 'more': ['精力消耗=-30%', '精力恢复速度=+10', '有效时间=9秒']}),
        ('long', UL, '永夜终幕', 0, 1, {'sp': 1262522, 'icon': 'C82008', 'text': '延长绝招的隐身时间，期间持续恢复专注值',
                                  'more': ['隐身时间=15秒 → 25秒', '专注值恢复=每秒 2% +5', '绝招范围内的我方人物同样生效', '范围=30米']}),
        ('encore', UL, '谢幕再演', 0, 3, {'sp': 1262523, 'icon': 'C82009', 'text': '发动绝招后，增加技艺的使用次数',
                                    'more': ['使用次数=+2', '有效时间=绝招隐身期间']}),
        ('solo', UL, '孤影终章', 7033001, 1, {'icon': 'C82010', 'text': '延长绝招的有效时间，但仅对自己生效；期间连击提升攻击力',
                                       'more': ['隐身时间=25秒', '连击1／2／3档=攻击力 +9%／+13%／+20%', '连击档=连续命中 17／30／45 次']}),
        ('hunt', UL, '幕中猎杀', 7032700, 1, {'icon': 'C82011', 'text': '绝招隐身期间打倒敌人时，提升攻击力',
                                           'more': ['攻击力=+15%', '有效时间=30秒']}),
        ('shade', AB, '暗夜匿踪', 7031800, 1, {'icon': 'C82013', 'text': '从背后使出致命一击后，身影变得难以辨识，并消除脚步声',
                                        'more': ['有效时间=10秒']})],
    # 技艺 entries 碎岩／怒意／狂血激发／碎骨重拳／秘术反冲, 绝招 entries 不朽巨碑（r2: own 2-point node）／巨碑王座／暴权／威慑／撼地巨碑, 能力 entries 狂怒／战意蓄势／绝对力量／磐石秘术.
    # New nodes = markers 1262820..33 (c0000.hks EldenNRRaiderTreeTick holds their rows); fixed hits follow the hero level (60410000's curve).
    4: [('rock', SK, '碎岩', 0, 1, {'sp': 1262566, 'icon': 'C82014', 'dir': '撼地狂战', 'text': '技艺反击踏地时，向前方放出五道岩石',
                                  'more': ['岩石伤害=物理 220', '强化反击=物理 330，范围更大']}),
        ('surge', SK, '狂澜追击', 0, 1, {'sp': 1262567, 'under': 'rock', 'icon': 'C88004', 'dir': '撼地狂战',
                                   'text': '技艺反击后，能直接派生轻攻击或重攻击', 'more': ['派生的第一击=速度 +100%，不易被打断']}),
        ('rage', SK, '怒意', 7031300, 1, {'icon': 'C83000', 'dir': '撼地狂战、浴血狂徒', 'text': '技艺发动期间受到攻击时，提升攻击力与精力上限',
                                       'more': ['攻击力=+10%', '精力上限=+20%', '有效时间=20秒']}),
        ('vengeance', SK, '血仇反奉', 0, 3, {'sp': 1262820, 'under': 'rage', 'icon': 'C83006', 'dir': '撼地狂战、浴血狂徒',
                                         'text': '技艺架式期间受到攻击后，强化这次反击，命中时恢复血量',
                                         'more': ['反击伤害=+25%', '造成的失衡力=+20%', '血量恢复=架式期间所受伤害的 60%，至多 25%']}),
        ('wrath', SK, '愈战愈勇', 0, 2, {'sp': 1264001, 'icon': 'C83001', 'under': 'rage', 'dir': '撼地狂战、浴血狂徒', 'text': '技艺架式期间受到攻击时，降低受到的伤害并提升攻击力，攻击命中时恢复血量', 'more': ['受到的伤害=每层 -4%', '攻击力=每层 +3%', '命中恢复血量=每层 0.5%，0.5秒一次', '最多叠加=5层，每次技艺 1层', '有效时间=30秒']}),
        ('bloodrush', SK, '狂血激发', 0, 3, {'sp': 1262821, 'icon': 'C89005', 'dir': '浴血狂徒', 'text': '发动技艺时，消耗血量直接施展强化反击',
                                         'more': ['消耗=最大血量 50%', '血量 50% 以下=不发动']}),
        # C87012; release credit/cost correction .
        # marker 1262895; c0000.hks EldenNRRaiderTreeTick adds 1262896 (stateInfo 13, every buildup emptied) and the native
        # frostbite / sleep / madness cures when W_SmashAttack2 starts
        ('purify', SK, '净化之躯', 0, 1, {'sp': 1262895, 'icon': 'C87012', 'text': '施展强化反击时，治愈所有异常状态',
                                     'more': ['异常状态累积=清空', '设计=瓦拉wa']}),
        ('immune', SK, '不侵之躯', 0, 1, {'sp': 1264000, 'icon': 'C85006', 'under': 'purify', 'text': '蓄力攻击期间，减轻异常状态的累积', 'more': ['异常状态累积=-50%']}),
        ('veteran', SK, '百战不殆', 0, 3, {'sp': 1264002, 'icon': 'C80115', 'text': '强化反击命中时，永久提升血量上限', 'more': ['血量上限=每层 +0.75%', '最多叠加=50层']}),
        ('blunt', SK, '碎骨重拳', 6500400, 1, {'icon': 'C83002', 'dir': '图腾霸主', 'text': '技艺命中敌人时，降低对方的攻击力',
                                        'more': ['敌人攻击力=-13%', '有效时间=13秒']}),
        ('roar', SK, '约战怒吼', 0, 2, {'sp': 1262822, 'under': 'blunt', 'icon': 'C89004', 'dir': '图腾霸主、撼地狂战',
                                    'text': '发动技艺时，吸引周围敌人攻击自己，并将敌人拉向自己', 'more': ['吸引时间=8秒', '拉近范围=10米']}),
        ('arcane', SK, '秘术反冲', 0, 2, {'sp': 1262823, 'icon': 'C88011', 'dir': '碑顶祭司',
                                      'text': '技艺期间受到攻击或反击命中时，恢复专注值；反击后强化魔法与祷告',
                                      'more': ['专注值恢复=20%，每次技艺一次', '魔法、祷告=伤害 +15%，咏唱加快', '有效时间=5秒']}),
        ('vein', SK, '岩脉秘法', 0, 2, {'sp': 1262833, 'under': 'arcane', 'icon': 'C87008', 'dir': '碑顶祭司',
                                    'text': '技艺后施放的下一次魔法或祷告，在目标处引发岩石震波，并累积强化反击与绝招量表',
                                    'more': ['震波伤害=180～357', '范围=5米', '强化反击累积=+20', '绝招量表=+1.5%']}),
        ('stele', UL, '不朽巨碑', 7310000, 2, {'icon': 'C83003', 'text': '墓碑落下时，提升周围我方人物的攻击力；延长墓碑与加攻的时间',   # r2 own 2-point node, not the entry
                                            'more': ['我方攻击力=+15%，30秒 → 45秒', '墓碑时间=20秒 → 30秒', '范围=12米']}),
        ('top', UL, '巨碑王座', 0, 2, {'sp': 1262568, 'icon': 'C83005', 'dir': '图腾霸主、碑顶祭司',
                                 'text': '站在墓碑顶上时，持续恢复血量与专注值', 'more': ['血量恢复=每秒 5%', '专注值恢复=每秒 7.5%']}),
        ('rite', UL, '高台秘仪', 0, 2, {'sp': 1262824, 'under': 'top', 'icon': 'C89011', 'dir': '碑顶祭司',
                                    'text': '站在墓碑顶上时，强化远程攻击、魔法与祷告，且不易被打落',
                                    'more': ['远程攻击、魔法、祷告=伤害 +15%', '专注值消耗=-15%']}),
        # 暴权  c0000.hks holds 1262816 (8884301 忍耐 copy) while near. 威慑 (「敌人受到伤害，
        # 削韧 +12%」): a private totem chain (碑震's way, judges 7208/7209) pulses 1262819 on enemies every second.
        ('tyrant', UL, '暴权', 0, 2, {'sp': 1262813, 'icon': 'C83004', 'dir': '图腾霸主、碑顶祭司',
                                   'text': '在墓碑周围时，动作不会被打断，并降低受到的伤害', 'more': ['受到的伤害=-30%', '范围=12米', '设计=咸咸鱼']}),
        ('aegis', UL, '王权庇荫', 0, 2, {'sp': 1262825, 'under': 'tyrant', 'icon': 'C80104', 'dir': '图腾霸主',
                                     'text': '墓碑周围的我方人物受到的伤害降低，强韧度与精力恢复速度提升',
                                     'more': ['受到的伤害=-15%', '受到的削韧=-30%', '精力恢复速度=+12', '范围=12米']}),
        ('awe', UL, '威慑', 0, 2, {'sp': 1262814, 'icon': 'C80105', 'dir': '图腾霸主、撼地狂战、碑顶祭司',
                                 'text': '墓碑周围的敌人受到的伤害与削韧增加',
                                 'more': ['敌人受到的伤害=+12%', '敌人受到的削韧=+12%', '范围=12米', '设计=咸咸鱼']}),
        ('quake', UL, '撼地巨碑', 0, 1, {'sp': 1262582, 'icon': 'C89013', 'dir': '图腾霸主、撼地狂战',   # v13; r3: 10%
                                   'text': '墓碑持续伤害周围的敌人', 'more': ['伤害=25～50，每 2秒一次', '伤害类别=绝招', '范围=18米']}),
        ('toll', UL, '碑鸣震地', 0, 2, {'sp': 1262826, 'under': 'quake', 'icon': 'C88010', 'dir': '图腾霸主、撼地狂战、碑顶祭司',
                                    'text': '在墓碑周围发动反击、蓄力攻击命中或施法时，引发震波；墓碑消失时爆裂，吹倒周围的敌人',
                                    'more': ['震波伤害=108～214，冷却 3.5秒', '爆裂伤害=288～570', '范围=12米', '伤害类别=绝招']}),
        ('boil', AB, '血沸狂袭', 0, 2, {'sp': 1262827, 'icon': 'C89007', 'dir': '浴血狂徒',
                                    'text': '血量较低时，提升攻击速度与精力恢复速度', 'more': ['血量 51% 以下=攻击速度 +10%，精力恢复速度 +15']}),
        ('laststand', AB, '绝境死斗', 0, 3, {'sp': 1262828, 'icon': 'C87003', 'dir': '浴血狂徒',
                                         'text': '好胜心发动时，短时间内不会倒下，攻击命中时恢复血量',
                                         'more': ['不会倒下=5秒', '血量恢复=每次命中 2.5%，0.5秒一次', '冷却时间=60秒']}),
        ('build', AB, '战意蓄势', 0, 3, {'sp': 1262829, 'icon': 'C88008', 'text': '蓄力攻击命中时，累积强化反击与绝招量表；受击时累积更多',
                                     'more': ['强化反击累积=+15', '绝招量表=+1.5%', '受击累积=+35%']}),
        # 1129 绝对力量  c0000.hks sets RaiderFollowupPlaybackRate 1.3 while charging near a totem
        ('might', AB, '绝对力量', 0, 2, {'sp': 1262812, 'icon': 'C89006', 'dir': '撼地狂战', 'text': '在墓碑周围时，提升重攻击的蓄力速度',
                                    'more': ['蓄力速度=+30%', '范围=12米', '设计=咸咸鱼']}),
        ('shock', AB, '撼山重击', 0, 3, {'sp': 1262830, 'under': 'might', 'icon': 'C83012', 'dir': '撼地狂战', 'text': '蓄力攻击命中时，在目标处引发冲击波',
                                     'more': ['冲击波伤害=150～297，冷却 1秒', '蓄力攻击失衡力=+15%', '范围=5米']}),
        ('leap', AB, '崩山跃击', 0, 3, {'sp': 1262831, 'under': 'might', 'icon': 'C87013', 'dir': '撼地狂战、浴血狂徒',
                                    'text': '双持同类武器攻击或跳跃攻击时，降低精力消耗与受到的伤害；跳跃攻击命中时，在目标处引发岩石震波',
                                    'more': ['精力消耗=-20%', '受到的伤害=-12%', '震波伤害=48～95', '范围=5米']}),
        ('stone', AB, '磐石秘术', 0, 2, {'sp': 1262832, 'icon': 'C80110', 'dir': '碑顶祭司',
                                     'text': '缩短魔法、祷告的咏唱时间；施法期间不易被打断，并降低受到的伤害', 'more': ['咏唱速度=相当于灵巧 +60', '受到的伤害=-20%']})],
    5: [('order', SK, '归于麾下', 0, 1, {'sp': 1262569, 'icon': 'C84004', 'text': '长按切换道具键，指挥家人攻击目标'}),
        ('side', SK, '家族羁绊', 7220000, 1, {'icon': 'C84008', 'text': '与家人并肩战斗期间，强化自身',
                                       'more': ['海伦在场=每秒恢复血量 1% +5', '弗雷德利克在场=攻击力 +10%', '塞巴斯蒂安在场=受到的伤害 -20%']}),
        ('flame', SK, '灵火附魔', 7220101, 1, {'icon': 'C84009', 'text': '召唤家人时，武器附加灵火',
                                            'more': ['{魔}魔力攻击力=+60', '{冻}冻伤累积=40', '有效时间=20秒']}),
        ('thrust', SK, '亡魂一刺', 0, 3, {'sp': 1268000, 'icon': 'C84016', 'text': '召唤海伦，在锁定的敌人背后使出致命一击', 'more': ['背刺伤害=270～470，冷却 20秒', '失去平衡的敌人=380～670，无冷却', '队友要使出致命一击时=改为连刺']}),
        ('kin', UL, '不死赞歌', 7031200, 1, {'icon': 'C84012', 'text': '发动绝招时，强化家人与我方人物',
                                          'more': ['攻击力=+25%', '有效时间=30秒', '范围=30米']}),
        ('burst', UL, '迸发灵火', 7011200, 1, {'icon': 'C84013', 'text': '绝招发动期间，引发灵火爆炸', 'more': ['爆炸范围=10米']}),
        ('gift', UL, '血之献礼', 7010900, 1, {'icon': 'C84014', 'text': '发动绝招时，以自己的血量为代价，完全恢复周围我方人物的血量',
                                           'more': ['自己的血量=-50%', '范围=30米']}),
        ('pain', UL, '化痛为怨', 7220201, 1, {'icon': 'C84015', 'text': '绝招发动期间受到伤害时，提升攻击力并恢复专注值',
                                           'more': ['攻击力=+25%，30秒', '专注值恢复=10%']}),
        ('all', UL, '家人齐聚', 0, 1, {'sp': 1262604, 'icon': 'C84011', 'text': '发动绝招时，召唤所有家人'}),
        ('stay', UL, '不归之魂', 0, 1, {'sp': 1262570, 'icon': 'C84010', 'under': 'all', 'text': '绝招召唤的家人，结束后依然在场'}),
        ('soul', AB, '汲魂', 6500500, 1, {'icon': 'C85000', 'text': '发动能力时，提升专注值上限',
                                       'more': ['专注值上限=每次 +0.75%～0.95%，最多 +51%', '最多叠加=60层']})],
    # r19 Apply 4 targeted polish fixes from r18 card review:
    # 1) 苦修 self-ailment penalty reduction -35% -> -20%;
    # 2) De-conflict 苦修 vs 血棘爆发 (血棘爆发 drops duplicate brand application, focuses on AoE bleed wave + 4 mutations);
    # 3) 深红烙印 duration changed to percentage (+60%) so it scales all brand sources cleanly;
    # 4) 留痕 becomes a standalone optional node (污浊混成 / 禁忌混成 hang under 元素护盾 instead).
    6: [
        # ---- 技艺 (11 nodes / 24 pts: 5 clean arms, 留痕 standalone)
        ('absorb', SK, '汲取', 0, 1, {'sp': 1262596, 'icon': 'C89010', 'text': '收集属性痕后，持续恢复血量与专注值',
                                      'more': ['血量恢复=每 0.5秒 +3', '专注值恢复=每 0.5秒 2% +2', '有效时间=2秒']}),
        ('phantom', SK, '魔女幻步', 0, 3, {'sp': 1262923, 'under': 'absorb', 'icon': 'C84202', 'dir': '混成魔女、纯咏法师',
                                         'text': '施展混合魔法期间可随时闪避，原地留下灵体幻影完成施放',
                                         'more': ['冷却时间=12秒']}),
        ('mirror', SK, '魔女的水镜', 0, 2, {'sp': 1262927, 'under': 'absorb', 'icon': 'C84209', 'dir': '混成魔女、不分方向',
                                          'text': '持有属性痕时，发动技艺的起手受到攻击，消耗 1枚属性痕张开水镜',
                                          'more': ['判定时间=起手 0.3秒', '可弹反的攻击=弹反并闪避', '其他攻击=免疫伤害并闪避', '触发时=专注值 +15，绝招量表 +4%', '设计=gebura']}),
        ('mburst', SK, '碎镜余波', 0, 1, {'sp': 1262905, 'under': 'mirror', 'icon': 'C84205', 'dir': '混成魔女、不分方向',
                                        'text': '魔女的水镜触发时，所耗属性痕在原地爆开，并为波及的敌人附上该属性痕', 'more': ['爆炸=范围 4米，无冲击，不削韧', '{魔}魔力=敌人受到的属性伤害 +10%，8秒', '{火}火焰=敌人陷入灼烧，净化我方异常状态', '{雷}雷电=我方精力恢复速度 +20，8秒', '{圣}圣光=我方恢复血量 15%']}),
        ('mback', SK, '镜返', 0, 0, {'sp': 1263874, 'under': 'mirror', 'icon': 'C84100', 'dir': '混成魔女、不分方向', 'text': '魔女的水镜弹反成功后，自动瞬移至敌人面前，施展致命一击'}),
        ('mstill', SK, '止水', 0, 0, {'sp': 1263875, 'under': 'mirror', 'icon': 'C87011', 'dir': '混成魔女', 'text': '触发魔女的水镜时，不再施展混合魔法', 'more': ['属性痕=消耗 1枚']}),
        ('corrupt', SK, '污浊混成', 0, 2, {'sp': 1262922, 'icon': 'C84106', 'dir': '混成魔女',
                                         'text': '混合魔法命中时，按所含属性累积对应异常状态',
                                         'more': ['{火}含火=累积出血', '{魔}含魔=累积冻伤',
                                                  '{圣}含圣=累积中毒', '{雷}含雷=累积骤死']}),
        ('mix', SK, '禁忌混成', 0, 2, {'sp': 1263876, 'icon': 'C85003', 'dir': '混成魔女',
                                            'text': '提升混合魔法的攻击力，但增加魔法与祷告消耗的专注值',
                                            'more': ['混合魔法攻击力=+10%', '魔法、祷告消耗的专注值=+30%']}),
        ('echo', SK, '留痕', 0, 2, {'sp': 1262903, 'icon': 'C84101', 'dir': '混成魔女',
                                    'text': '施展混合魔法后，保留最后 1枚属性痕'}),
        ('brush', SK, '拂痕', 0, 0, {'sp': 1262932, 'icon': 'C87010', 'dir': '混成魔女、不分方向',
                                     'text': '长按技艺，清除最后收集的 1枚属性痕', 'more': ['长按时间=0.6秒', '恢复=血量 8%，专注值 8%', '闪避=向移动方向', '设计=橙子果园']}),
        ('solo_abs', SK, '纯粹元素', 0, 0, {'sp': 1262928, 'icon': 'C84104', 'dir': '混成魔女',
                                          'text': '只收集自己在敌人身上留下的属性痕；我方人物受击留下的仍可收集',
                                          'more': ['设计=哈气猫猫']}),
        ('pact', SK, '魔女契约', 0, 1, {'sp': 1262917, 'under': 'solo_abs', 'icon': 'C84114', 'dir': '血歌祭司、混成魔女',
                                      'text': '对我方人物使用技艺与之结契，可收集其留下的属性痕；收集时为其武器附魔',
                                      'more': ['收集时=双方专注值 +8', '武器附魔=对应属性，8秒', '双人队伍=自动结契']}),
        ('revive', SK, '复苏之光', 0, 3, {'sp': 1262912, 'icon': 'C84110', 'dir': '血歌祭司',
                                        'text': '收集我方人物身上的属性痕时，双方解除异常状态并恢复；施展混合魔法时为周围我方人物附上属性痕',
                                        'more': ['恢复=血量 12%，专注值 +10', '附痕=15米内无属性痕的我方人物']}),
        # ---- 绝招 (9 nodes / 21 pts: 3 clean trunks)
        ('brand', UL, '深红烙印', 7034301, 2, {'icon': 'C85004', 'dir': '纯咏法师、荆棘苦修、不分方向',
                                              'text': '延长鲜血烙印的有效时间，并提升我方攻击带烙印敌人时的血量与专注值恢复',
                                              'more': ['有效时间=+60%', '恢复量=血量、专注值 +25%']}),
        ('reap', UL, '血印蔓延', 0, 2, {'sp': 1262934, 'under': 'brand', 'icon': 'C89009', 'dir': '荆棘苦修',
                                      'text': '带鲜血烙印的敌人倒下时，烙印会向周围敌人蔓延，并累积绝招量表',
                                      'more': ['范围=10米', '绝招量表=+8%，每次绝招至多 +16%']}),
        ('cataclysm', UL, '鲜血咏唱', 0, 3, {'sp': 1262936, 'under': 'brand', 'icon': 'C20008', 'dir': '纯咏法师、荆棘苦修',
                                           'text': '发动绝招后，以血量代替专注值与精力；但自己的鲜血烙印恢复大幅降低',
                                           'more': ['血量消耗=专注值的 3倍，精力的 1倍', '有效时间=最长 10秒', '提前结束=血量低于 35%', '鲜血烙印恢复量=-90%，仅限自己']}),
        ('shatter', UL, '满溢元素', 0, 2, {'sp': 1262916, 'under': 'brand', 'icon': 'C84113', 'dir': '混成魔女',
                                         'text': '发动绝招时随机补满异色属性痕；以混合魔法打倒带烙印敌人时，重填刚才所用的属性痕',
                                         'more': ['重填=每次绝招限 1次']}),
        ('agony', UL, '苦修', 0, 2, {'sp': 1262929, 'icon': 'C84108', 'dir': '荆棘苦修',
                                     'text': '减轻陷入异常状态时的血量与专注值损失；收集敌人身上的属性痕时自身出血，并印上鲜血烙印',
                                     'more': ['异常状态损失=-20%', '鲜血烙印=有效时间 8秒', '冷却时间=40秒']}),
        ('blood', UL, '血祭', 0, 2, {'sp': 1262915, 'icon': 'C85005', 'dir': '荆棘苦修',
                                   'text': '发动绝招时触发自身出血，并提升攻击力',
                                   'more': ['攻击力=+16%', '有效时间=20秒']}),
        ('thorn_bloom', UL, '血棘爆发', 0, 3, {'sp': 1262930, 'under': 'blood', 'icon': 'C84212', 'dir': '荆棘苦修',
                                             'text': '自身陷入异常状态时，震开罪恶血棘造成伤害与出血，并依异常种类触发效果',
                                             'more': ['罪恶血棘=范围 6米，冷却 12秒', '{血}苦修出血=仅在目标脚下引发血棘贯刺', '{血}其他出血=震开血棘并在目标脚下贯刺', '{冻}自身冻伤=受到的伤害 -15%，8秒', '{毒}中毒／腐败=每秒恢复专注值 3，8秒', '{狂}自身发狂=专注值 +30，不损失专注值']}),
        ('undying', UL, '鲜血圣域', 0, 3, {'sp': 1262914, 'icon': 'C84112', 'dir': '血歌祭司',
                                         'text': '发动绝招展开鲜血结界，结界内的我方人物动作不会被打断，展开后短时间内不会倒下，并缓慢救援倒地者',
                                         'more': ['结界=12米，有效时间 12秒', '结界内=动作不会被打断', '展开后 3秒内=不会倒下', '救援=每秒 10.4，共 125']}),
        ('palace', UL, '智慧之宫殿', 0, 2, {'sp': 1262931, 'under': 'undying', 'icon': 'C84200', 'dir': '血歌祭司、纯咏法师',
                                          'text': '绝招期间，提升自己与周围我方人物的咏唱与精力恢复速度，并降低专注值消耗',
                                          'more': ['咏唱速度=虚拟灵巧 +120', '专注值消耗=-20%', '有效时间=12秒', '范围=15米', '设计=gebura']}),
        # ---- 能力 (5 nodes / 10 pts: 3 clean trunks)
        ('feather', AB, '连咏', 0, 2, {'sp': 1262901, 'icon': 'C84215', 'dir': '纯咏法师',
                                       'text': '连续施展魔法、祷告或技艺时逐步提升咏唱速度；魔法与祷告交替施展时额外叠加 1层',
                                       'more': ['咏唱速度=每层虚拟灵巧 +15', '最多叠加=4层', '停止施法 3秒后=每 2秒 -1层', '收集属性痕=重新计时']}),
        ('star_chase', AB, '元素追击', 0, 3, {'sp': 1262904, 'under': 'feather', 'icon': 'C84204', 'dir': '纯咏法师',
                                            'text': '连咏叠满 4层时降低专注值消耗，施法时按最新属性痕放出追踪法弹',
                                            'more': ['专注值消耗=-15%', '冷却时间=3秒', '无属性痕=放出辉剑', '魔／火／雷／圣=辉剑／火球／雷枪／光环']}),
        ('realm', AB, '魔法之境', 7032800, 1, {'icon': 'C85007', 'dir': '纯咏法师、血歌祭司', 'text': '收集属性痕时，触发「魔法之境」',
                                            'more': ['{魔}魔力攻击力=+15%', '范围=4.2米', '领域时间=30秒，冷却 30秒']}),
        ('sanctum', AB, '元素之境', 0, 2, {'sp': 1262919, 'under': 'realm', 'icon': 'C84115', 'dir': '血歌祭司、纯咏法师',
                                         'text': '魔法之境变为元素之境，提升领域内自己与我方人物的属性攻击力',
                                         'more': ['属性攻击力=魔、火、雷、圣 +15%', '范围=4.2米 → 6米']}),
        ('vow_echo', AB, '赐福生痕', 0, 2, {'sp': 1262925, 'icon': 'C84211', 'dir': '血歌祭司',
                                          'text': '施展恢复、增益或防护类法术时，为周围我方人物附上未持有的异色属性痕，并返还专注值',
                                          'more': ['范围=15米', '专注值返还=消耗量的 20%', '冷却时间=10秒']})],
    7: [],
    8: [('rate', SK, '专注凝视', 7036200, 1, {'icon': 'C85008', 'text': '减缓技艺进行率的下降幅度'}),
        ('aid', SK, '援护分析', 7036300, 1, {'icon': 'C85009', 'text': '对我方人物使用技艺时，提升对方的攻击力',
                                          'more': ['攻击力=+15%', '有效时间=30秒']}),
        ('self', SK, '自析', 6500800, 1, {'icon': 'C85010', 'text': '对自己使用技艺时，减少消耗的专注值',
                                       'more': ['专注值消耗=-15%', '有效时间=40秒']}),
        ('rune', SK, '求知馈赠', 7036500, 1, {'icon': 'C85011', 'text': '每次使用技艺增加样本，能获得卢恩', 'more': ['卢恩=每次 1300']}),
        ('shield', SK, '护盾冲击', 7036601, 1, {'icon': 'C85012', 'text': '以技艺的护盾格挡时产生冲击波，大幅降低敌人的减伤率',
                                             'more': ['敌人受到的伤害=+50%', '有效时间=6秒', '冲击波范围=2米 → 4米']}),
        ('erode', UL, '连结侵蚀', 7036400, 1, {'icon': 'C85013', 'text': '对已用绝招连结的敌人，持续造成伤害',
                                            'more': ['伤害=每秒 0.15% +20', '有效时间=20秒', '范围=30米']}),
        ('break', UL, '连结破防', 7036701, 1, {'icon': 'C85014', 'text': '降低被绝招连结的敌人的异常状态抵抗力',
                                            'more': ['异常状态累积=+35%', '有效时间=20秒', '范围=30米']}),
        ('feint', AB, '佯攻弹反', 8979500, 1, {'icon': 'C86000', 'text': '佯攻时可以弹反'}),
        ('flask', AB, '圣杯投掷', 0, 3, {'sp': 1262572, 'icon': 'C85015', 'text': '分析自己后，能在空中投掷圣杯瓶',
                                     'more': ['落点治疗=自己 150，我方人物 300', '爆炸=物理 600', '能救起倒地的我方人物']})],
}
# r66: the hero's own 技艺／绝招／能力 cards (the game's menu texts, menu_dlc01 412100+h／414100+h／416100+h, cut into lines;
# 冷却时间 = HeroParam characterAbilityCooldown)
ROOT = {
    0: (['拉不拉得动，取决于目标的体格', '有利于破坏敌人的防御', '长按时能瞄准', '冷却时间=8秒'],
        ['身体会因反作用力后退，并残留些许绝招量表', '长按时加强冲击力道，并停留在原地', '爆炸范围=3米，长按 4.5米'],
        ['死亡后复活，或触碰赐福后，能再次使用']),
    1: (['被卷进气流的敌人会被吸向中心', '能拨开轻型的远攻道具', '长按时扩大有效范围', '冷却时间=13.5秒'],
        ['停留空中时能移动', '俯冲的攻击有利于救援我方', '长按时，落地后持续保护周围我方人物'],
        ['防御强度大幅提升', '持盾防御期间无法冲刺']),
    2: (['弱点会短暂显露，累积伤害就能破坏', '弱点被破坏的敌人会失去平衡', '再次制造弱点，能延长显露时间', '冷却时间=10秒'],
        ['能射穿各种敌人、地形与建筑物', '长按时维持拉弓，瞄准目标'],
        ['效果也能扩及我方人物']),
    3: (['幻影承受的伤害，会转为幻觉痛侵袭本尊', '各种动作下都能使用', '冷却时间=12秒'],
        ['敌人看不见自己后，会随意移动，变得毫无防备', '隐身时间=15秒'],
        ['抑制攻击、闪避的精力消耗', '最多连续闪避=2次']),
    4: (['架式=受到的伤害 -75%，致命伤害时保留一丝血量', '强化后，体型偏大的敌人也会陷入僵直', '冷却时间=12秒'],
        ['墓碑会强化周围我方人物，并伤害周围的敌人', '墓碑能挡下箭矢、炮弹，也能爬上去'],
        ['受到一定损伤后=下次反击变为强化反击', '血量 25% 以下=攻击力 +50%，10秒']),   # r3
    5: (['海伦行动敏捷，弗雷德利克充满力气，塞巴斯蒂安满心慈爱', '海伦=持弩，后跳后接连射',
         '塞巴斯蒂安会咆哮放出怨魂', '弗雷德利克=锤子附加灵火，受到的伤害 -30%', '塞巴斯蒂安=攻击力 +20%，受到的伤害 -20%'],
        ['能让濒死的我方人物脱离险境', '召唤出的家人也会变为不死状态',
         '在场的家人一同发动攻击', '海伦=连射三轮', '弗雷德利克=引发灵火爆炸', '塞巴斯蒂安=喷出三道吐息'],   # v17 card_fit
        ['死灵会自行活动，逐渐崩坏后消失']),
    6: (['对带有属性痕的目标使用技艺，可收集属性痕并恢复专注值', '集满三个属性痕，即可施展对应的混合魔法', '属性痕的组合越复杂，混合魔法越强'],
        ['鲜血烙印会增加敌人受到的伤害', '攻击带烙印的敌人，能恢复血量与专注值'],
        ['敌我受到魔、火、雷、圣属性伤害时，会留下对应属性痕', '我方人物身上的属性痕也能收集']),
    8: (['持续观察能提升探索的进行率', '冷却时间=12秒'],
        ['对已连结敌人的伤害，会散播至其他敌人', '能恢复已连结我方人物的血量', '已连结敌人造成的伤害，会传回给对手'],
        []),
}

# 玛莲妮亚 is no tree of her own: 技艺, 绝招 and 能力 are each a free two-way pick (picking hers puts its marker on: Core, OpTree
# raw entry, synced row), the stance follows 技艺 or 能力. Names = the game's (HeroParam 8 texts follow the picks per machine).
# Each relic node puts its own marker on (HKS EldenNRExecutorRelicUpdate routes it; the relic's own id still works for relics
# already owned). 精准格挡回血 (707072/707073) and 水鸟之舞 (331800..331803) wire the Malenia mod's unused rows.
EXEC_MARK = {'skill': 1262500, 'ult': 1262501, 'pass': 1262502}
# official menu_dlc01; hers = HeroParam 8's ids, rewritten where the mod's said nothing, scripts/tree/exec_fmg.ps1); her 技艺 and
# 绝招 show her own art (MenuIcon 47916 / 47917, private atlas SB_MenuIcon_Malenia_20261025; cut to data/icons-extra).
# release-slash hit (9778642, 2 %; other hits only with the goods 9778630)
EXEC_FORMS = [('妖刀', U.card('能拔出妖刀，利用“拨开攻击”，让敌人的攻击失效', ['重复拨开攻击能解放刀身，拔刀期间无法冲刺',
                                                                    '拔刀时进入平静，平静中重击进入力量',   # v17 card_fit
                                                                    '平静=命中回血 1%～2%，圣属性攻击力 +10',   # v17: every hit
                                                                    '力量=动作加快，受到的伤害 +20%，附加命定之死'])),
              ('水鸟架势', U.card('成功格挡攻击或受到伤害时，发动特殊反击', ['需要装备可使用水鸟架势的武器', '技艺冷却=20 秒']))]
EXEC_FORM_ICON = [None, 'M47916']
EXEC_ULTS = [{'name': '熔炉百相之兽', 'kind': 'own', 'desc': U.card('能变成初始野兽的模样', ['化为野兽模样的期间，只能使用固定的攻击手段，也会持续消耗绝招量表', '再次发动能够中止变身', '跳跃期间，对着墙壁再次跳跃，能使出踢墙跳跃',
                                                                       '叼起濒死队友后会持续咀嚼，救援队友并恢复自身血量', '叼着队友时蓄力咆哮，能吐出队友并直接救起，攻击落地处周围的敌人',
                                                                       '平静心境化为日兽，力量心境化为影兽，没有心境化为日兽',   # v13
                                                                       '日兽=血量上限翻倍，受到的伤害 -35%，最长 17秒', '影兽=攻击力 +35%，受到的伤害 +20%，最长 14秒'])},
             {'name': '水鸟回旋', 'kind': 'swap', 'icon': 'M47917', 'desc': U.card('施展致命回旋斩，造成随武器攻击力提升的巨额伤害', ['需要装备可使用水鸟架势的武器']), 'fx': EXEC_MARK['ult']}]
EXEC_PASS = [('不屈', U.card('从异常状态恢复时，能获得活性效果', ['活性=攻击力 +20%，精力恢复速度 +15，20秒'])),   # 707070／707071
             ('玛莲妮亚意志', U.card('每次成功命中都会恢复血量，血量越低，效果越强', ['血量越高，格挡消耗的精力越少，精力恢复越快', '致命一击伤害提升']))]
EXEC_ICON = {'ghost': 'C86001', 'release': 'C86002', 'gauge': 'C86003', 'pursue': 'C86004', 'deflect': 'C86005',   # r66
             'thrice': 'C86006', 'reset': 'C86007', 'roar': 'C86008', 'fury': 'C86009', 'enchant': 'C86010', 'phantom': 'C86011',
             'revive': 'C86012', 'tenacity': 'C86013', 'evade': 'C86014', 'dance': 'C86015',
             'charge': 'C87001', 'aggro': 'C87005', 'echo_counter': 'C86005', 'echo_follow': 'C86004', 'echo_tenacity': 'C86013', 'blade_coat': 'C86010', 'after': 'C87002', 'sun': 'C89000', 'shadow': 'C89001',   # v12
             'sunonly': 'C89002', 'shadowonly': 'C89003', 'ride': 'C90000', 'lastult': 'C89014', 'shelter': 'C83014', 'sword': 'C88004', 'tough': 'C84007', 'allguard': 'C88003', 'king': 'C90002'}   # v13
EXEC_UNDER = {'sunonly': 'sun', 'shadowonly': 'shadow', 'shelter': 'ride', 'king': 'ride'}   # v13
EXEC_NODES = [   # (id, branch, name, needs (skill form / 绝招 / 能力 option, or None), cost, marker, text, more lines)
    ('ghost', SK, '鬼气', ('form', '妖刀'), 1, 1262504, '提升技艺发动期间的攻击力，但攻击时会降低减伤率',
     ['技艺攻击力=+35%', '攻击后 5秒内，受到的伤害=+40%']),
    ('release', SK, '妖刀饮血', ('form', '妖刀'), 1, 1262505, '在技艺发动期间，妖刀进入解放状态时，能恢复血量', ['血量恢复=5% +100']),
    ('charge', SK, '弹反充能', ('form', '妖刀'), 1, 1262575, '以妖刀弹开攻击时，累积绝招量表', ['绝招量表=+20，强力弹开 +35']),
    ('allguard', SK, '八方无隙', ('form', '妖刀'), 2, 1264174, '拔出妖刀期间，能格挡并拨开来自任何方向的攻击', ['格挡范围=120度 → 360度']),
    ('aggro', SK, '杀气', ('form', '妖刀'), 1, 1262598, '拔出妖刀期间，吸引敌人攻击自己', ['仇恨值=+3000', '设计=胆小菇']),
    ('echo_counter', SK, '影切', ('form', '妖刀'), 1, 8975207, '以妖刀完美拨开攻击时，唤出残影反击', ['反击=物理85，削韧10', '反击附带妖刀的附魔效果']),
    ('echo_follow', SK, '重影斩', ('form', '妖刀'), 1, 8975208, '使出解放斩时，唤出残影随之追斩', ['追斩=本体每刀伤害的70%', '设计=咸咸鱼']),
    ('echo_tenacity', SK, '斩厄立身', ('form', '妖刀'), 1, 8975209, '挥出解放斩后，清除异常累积并触发不屈', ['不屈冷却时间=15秒']),
    ('blade_coat', SK, '千变妖锋', ('form', '妖刀'), 1, 8975220, '拔出妖刀时，随机为刀身附加一种属性或异常状态，收刀后消失', ['平静不再附加圣属性，力量不再附加命定之死', '属性=火、魔力、雷、圣，攻击力 +35', '异常状态=出血、毒、冻伤、睡眠、腐败', '异常累积=每次命中 30']),
    ('gauge', SK, '迎击充能', ('form', '水鸟架势'), 1, 1262510, '技艺反击成功时，恢复绝招量表', ['绝招量表=+10%']),
    ('pursue', SK, '残心追斩', ('form', '水鸟架势'), 1, 1262511, '技艺反击成功后，下一次轻攻击追加一次反击', []),
    ('after', SK, '残影', ('form', '水鸟架势'), 1, 1262576, '技艺反击成功后，短暂无敌', ['无敌时间=1秒']),
    # is a private copy without 707072's state 2294 gate (heroes_reg.py)
    ('deflect', SK, '刹那见切', None, 1, 1262516, '精准格挡时恢复血量和精力，并短暂提升攻击力',
     ['恢复=血量 1.5%、精力 5%', '攻击力=+7%，圣属性 +20%，7秒', '精力恢复速度=+5，7秒', '技艺冷却=-30%，7秒']),
    ('thrice', SK, '三度见切', ('form', '水鸟架势'), 3, 1262512, '精准格挡或技艺反击成功三次后，下次技艺使出绝招斩击，强化异常积累', []),
    ('reset', SK, '残心', ('form', '水鸟架势'), 1, 1262513, '发动绝招时，重置技艺冷却', []),
    ('sun', UL, '黄金百相', ('ult', '熔炉百相之兽'), 3, 1262573, '日兽命中时治疗周围我方人物，咆哮放出圣光束，下砸治疗周围我方人物',
     ['治疗=2% +8，3秒一次，最多 4次', '下砸治疗范围=5米']),
    ('sunonly', UL, '白昼化身', ('ult', '熔炉百相之兽'), 1, 1262594, '发动绝招时，总是化为日兽', []),
    ('shadow', UL, '命定百相', ('ult', '熔炉百相之兽'), 3, 1262574, '影兽攻击附加火焰灼烧，咆哮、下砸施加命定之死',
     ['灼烧=每秒 0.1% +6，2秒', '命定之死=每秒 0.1% +2，3秒', '咆哮范围=7米，下砸 4.5米']),
    ('shadowonly', UL, '暗影化身', ('ult', '熔炉百相之兽'), 1, 1262595, '发动绝招时，总是化为影兽', []),
    ('roar', UL, '野兽活力', ('ult', '熔炉百相之兽'), 1, 1262506, '在绝招发动期间，能以咆哮恢复血量', ['血量恢复=每次 15%']),
    ('fury', UL, '兽之怒', ('ult', '熔炉百相之兽'), 1, 1262507, '在绝招发动期间，能提升攻击力', ['绝招攻击力=+20%']),
    ('ride', UL, '兽背同行', ('ult', '熔炉百相之兽'), 1, 1262540, '在绝招发动期间，周围我方人物能坐到背上', ['乘坐期间，能使用武器、法术与道具', '人数=2人', '坠落=1秒内损失血量 12%', '状态=测试中']),

    ('shelter', UL, '兽背庇护', ('ult', '熔炉百相之兽'), 3, 1264118, '坐在背上的我方人物受到伤害时，由自己代为承受', ['代为承受=95%', '黑夜雨伤害=-90%', '绝招时间=每名乘坐者 +10秒', '状态=测试中']),
    ('king', UL, '王狼合体', ('ult', '熔炉百相之兽'), 3, 1264176, '在绝招发动期间，坐在背上的我方人物能与自己合体，化为多头巨狼', ['合体=坐在背上时按绝招键', '合体时间=至绝招结束', '首次合体=绝招时间 +15秒', '我方轻攻击=衔起自己的武器横扫', '我方重攻击=吐出火球', '我方防御=喷火', '火球与喷火=视为战技、重攻击、魔法、祷告、射击', '两头同时喷火=中间的头一同喷火', '攻击力=+30%', '受到的伤害=-20%', '状态=测试中']),
    ('sword', UL, '兽口衔剑', ('ult', '熔炉百相之兽'), 0, 1264122, '在绝招发动期间，改用衔在口中的大剑攻击', ['轻攻击=四段连击', '重攻击=两段连击', '冲刺攻击=飞扑斩击', '状态=测试中']),
    ('tough', UL, '坚韧兽躯', ('ult', '熔炉百相之兽'), 3, 1264125, '延长绝招时间，提升绝招期间的减伤率与血量上限，但降低攻击力', ['绝招时间=+10秒', '受到的伤害=-30%', '血量上限=+25%', '攻击力=-20%', '状态=测试中']),
    ('lastult', UL, '残息反噬', None, 3, 1264108, '绝招量表已满时，受到致命伤害会免疫该次伤害，并自动发动绝招', ['抓取攻击、骤死=不触发', '设计=胆小菇']),
    ('enchant', UL, '斑斓附魔', ('ult', '水鸟回旋'), 1, 1262514, '武器未附魔时，发动绝招随机附加一种异常状态',
     ['异常状态=出血、毒、睡眠、冻伤、腐败', '有效时间=22秒']),
    ('phantom', UL, '幻影追斩', ('ult', '水鸟回旋'), 3, 1262515, '发动绝招后，幻影再次挥出斩击', ['幻影伤害=武器攻击力 180%', '范围=6米']),
    # v15: it runs from the 水鸟回旋 start (9778514), whatever the 能力: under that 绝招, not the 能力 pick
    ('dance', UL, '水鸟之舞', ('ult', '水鸟回旋'), 1, 1262517, '发动水鸟回旋后，受到的伤害降低，连击时提升攻击力',
     ['受到的伤害=-30%，6秒', '连击=17／30／45／60 次', '攻击力=+5%／10%／15%／25%，7秒']),
    ('revive', AB, '不屈回生', ('pass', '不屈'), 1, 1262508, '发动能力时，能缓慢恢复血量', ['血量恢复=每秒 0.27% +3', '有效时间=60秒']),
    ('tenacity', AB, '死战不屈', ('pass', '不屈'), 1, 1262509, '强化能力的效果，但降低对异常状态的抵抗力',
     ['攻击力=+10%', '有效时间=20秒', '异常状态抵抗力=-80']),
]
# 玛莲妮亚's 转职 (DESIGN-r2 转职 table, 执行者（玛莲妮亚的）): her two relics as they are, two new (Lv1, Lv12 from vanilla rows)
EXEC_CLASS_OWN = [('感力', 9702804, 9702800), ('感应', 9702805, 9702900)]   # (name, relic SpEffect, its heroStatusModifier)
EXEC_CLASS_NEW = {'信仰': {FA: (2, 17), MI: (1, 10), DX: (-2, -13)},   # 信 301100, 集 300000, 灵 302100
                  '集中': {MI: (1, 10), EN: (1, 5), FA: (-1, -6)}}      # 集 300000, 耐 305000, 信 305100
HSP_EXTRA = {r['id']: {c['internalName']: c['value'] for c in r['cells']}   # EXEC_CLASS_OWN's HeroStatusParam rows (t5 dump)
             for r in json.loads((W / 'data/inv/hero-status-malenia.json').read_text(encoding='utf-8-sig'))['rows']}

HERO_DIRS = {1: [('风暴战士', '倾向力敏，旋风和重攻击打伤害', ['蓄力旋风大幅加伤，打完耗尽精力', '蓄力重攻击、双持连击收尾放出旋风',
                                                     '绝招落地卷起旋风，长按展开领域', '攻击速度提升']),
                 ('钢铁守卫', '倾向力气，吸引敌人，举盾护住我方', ['发动技艺吸引敌人，举盾为周围我方减伤',
                                                         '蓄力旋风推进敌群，吸成一团再爆开吹倒', '钢铁防御步移更快，防御成功放出冲击波',
                                                         '挡下攻击累积绝招量表']),
                 ('圣风守望', '倾向集信，保护我方', ['旋风变为圣属性，为其中的我方回血', '技艺提升减伤，举盾为周围我方减伤',
                                             '绝招为周围我方减伤']),
                 ('不分方向', '哪个方向都用得上', ['旋风停留更久', '绝招治疗周围我方，落地形成上升气流', '更多武器能用蓄力防反'])]}
HERO_IDEA = {1: '三个方向：风暴战士（暴风、风暴奔袭、风暴重击）、钢铁守卫（守卫战吼、白翼庇佑、钢铁防御）、圣风守望（恩惠之风、风暴障壁）；技艺不分形态'}
HERO_DIRS[4] = [('撼地狂战', '倾向力敏，蓄力重击打出强化反击', ['蓄力攻击引发冲击波，跳跃攻击震地', '拉近敌人，硬吃攻击打出强化反击',
                                                     '反击后直接派生追击']),
                ('图腾霸主', '倾向力气，用墓碑守住阵地', ['墓碑周围不会被打断，我方减伤', '墓碑周围的敌人更容易受伤', '墓碑持续震击敌人，消失时爆裂']),
                ('浴血狂徒', '倾向力气、感应，以血换攻', ['消耗血量直接强化反击', '血量越低，攻击越快', '好胜心发动时短时间内不会倒下']),
                ('碑顶祭司', '倾向集信，手杖与圣印记施法', ['站在墓碑顶上强化魔法、祷告', '施法时不易被打断，命中时引发岩石震波', '反击后恢复专注值，强化施法']),
                ('不分方向', '哪个方向都用得上', ['延长墓碑时间', '蓄力攻击命中累积强化反击与绝招量表'])]   # r3
HERO_IDEA[4] = '四个方向：撼地狂战（撼山重击、崩山跃击、约战怒吼）、图腾霸主（暴权、王权庇荫、威慑、碑鸣震地）、浴血狂徒（狂血激发、血沸狂袭、绝境死斗）、碑顶祭司（高台秘仪、磐石秘术、岩脉秘法）；技艺不分形态'   # r3
HERO_DIRS[6] = [
    ('纯咏法师', '倾向智力或信仰，连续施法加快咏唱并追击',
     ['连续施法加快咏唱，叠满后降低专注值消耗并凝聚追踪法弹',
      '延长并强化鲜血烙印，绝招后以血量代替专注值与精力']),
    ('混成魔女', '倾向智信、感应，主打混合魔法与异常累积',
     ['提升混合魔法攻击力并累积异常状态，也可保留最后 1枚属性痕',
      '只收集自己与结契我方的属性痕，施展混合魔法时可闪避留影']),
    ('荆棘苦修', '倾向智信、感应，借自身异常状态引爆血棘',
     ['绝招触发自身出血并提升攻击力，陷入异常时震开血棘、引发不同效果',
      '可减轻异常状态损失，收集敌人属性痕时自身出血、印上烙印并引发血棘贯刺']),
    ('血歌祭司', '倾向集信，以结界与属性痕支援我方',
     ['绝招展开结界保护并救援我方，同时为周围我方加快咏唱、降低消耗',
      '元素之境提升我方属性攻击力；为我方附上属性痕，收集时解除异常并恢复']),
    ('不分方向', '哪个方向都用得上',
     ['收集属性痕恢复血量与专注值，施展混合魔法期间可闪避留影',
      '技艺起手受击时以水镜弹反并引爆属性痕，延长并强化鲜血烙印'])]
HERO_IDEA[6] = '四个流派：纯咏法师（连咏、元素追击、深红烙印、鲜血咏唱）、混成魔女（留痕、污浊混成、禁忌混成、纯粹元素、魔女契约、魔女幻步）、荆棘苦修（苦修、血棘爆发、血祭、血印蔓延）、血歌祭司（鲜血圣域、智慧之宫殿、复苏之光、元素之境、赐福生痕）；24个零长按机制节点／52点（7个3点大节点）'
PICK_ROWS = list(U.PICK_ROWS)   # 送葬者's (and the shared ones)
START_SORC = 1262250   # v23: 隐士's 魔法 rows (2128 relic copies), 1262250..1262259; + 卡利亚迅剑 1262260
HERO_STATUS_ROWS = list(U.HERO_STATUS_ROWS)
NODE_FX = []                     # (hero, node id, AttachEffect)
OWN_WEAPON = {9: 11750000}


def node(h, i, br, name, par, desc, typ='normal', cost=None, opts=None, icon=None):
    n = U.node(i, br, name, par, desc, 'h' if typ == 'normal' else 'n', typ, cost, opts=opts, icon=icon)
    p = f'h{h}_'
    n['id'] = p + i
    n['parents'] = [x if x == 'ult' else p + x for x in par]
    return n


def kit(h):
    s = SPEC[h]
    own_name, own_id, own_cat = s['own']
    OWN_WEAPON[h] = own_id
    cats = {own_cat} | {CAT.get(o, o) for o in s['pool']}
    seal = s.get('seal') or '圣印记' in s['extra']
    out = [node(h, 'kit', GE, '行囊', [], '', 'info')]
    # 转职
    opts, rows = [], []
    for k, (sp, mod) in enumerate(zip(OWN_SP[h], OWN_MOD[h])):
        d = {x: HSP[mod + 1][x] for x in STATS if HSP[mod + 1][x]}
        opts.append((OWN_NAME[h][k], class_text(d), 'h'))
        rows.append({'id': CLASS_BAND + 10 * h + k, 'relic': sp, 'node': 'class', 'name': OWN_NAME[h][k], 'hero': h})
    for k, (nm, st) in enumerate(NEW[h].items()):
        mod = 300200 + 1000 * h + 100 * k
        opts.append((nm, class_text({x: v[1] for x, v in st.items()}), 'n'))
        rows.append({'id': CLASS_BAND + 10 * h + 2 + k, 'relic': OWN_SP[h][0], 'node': 'class', 'name': nm, 'hero': h,
                     'set': {'heroStatusModifier': mod}})
        for lv in (0, 1):
            HERO_STATUS_ROWS.append({'id': mod + lv, 'src': OWN_MOD[h][0] + lv, 'name': f'夜咒 转职「{nm}」（{tc.HEROES[h].name}）',
                                     'set': {x: st.get(x, (0, 0))[lv] for x in STATS}})
    if h == 7:   # 玛莲妮亚's: k 4..7
        for k, (nm, sp, mod) in enumerate(EXEC_CLASS_OWN):
            d = {x: v for x, v in HSP_EXTRA[mod + 1].items() if v}
            opts.append((nm, class_text(d), 'h'))
            rows.append({'id': CLASS_BAND + 10 * h + 4 + k, 'relic': sp, 'node': 'class', 'name': nm, 'hero': h})
        for k, (nm, st) in enumerate(EXEC_CLASS_NEW.items()):
            mod = 300200 + 1000 * h + 100 * (k + 2)
            opts.append((nm, class_text({x: v[1] for x, v in st.items()}), 'n'))
            rows.append({'id': CLASS_BAND + 10 * h + 6 + k, 'relic': OWN_SP[h][0], 'node': 'class', 'name': nm, 'hero': h,
                         'set': {'heroStatusModifier': mod}})
            for lv in (0, 1):
                HERO_STATUS_ROWS.append({'id': mod + lv, 'src': OWN_MOD[h][0] + lv, 'name': f'夜咒 转职「{nm}」（{tc.HEROES[h].name}）',
                                         'set': {x: st.get(x, (0, 0))[lv] for x in STATS}})
    # or opposite ways (kOptStat / kStatPickMax; the game's own 18 class lines are one at a time, compatibilityId 900)
    n = node(h, 'class', GE, '能力倾向', ['kit'], '', 'pickSet', opts=opts)
    for o, r in zip(n['options'], rows):
        o['start'] = r['id']
        o['cost'] = U.KIT_COST['class']   # DESIGN-r2 315: each 转职 counts on its own, as 送葬者's (2)
    PICK_ROWS.extend(rows)
    out.append(n)
    # 魔法学派、祷告信仰是十名角色共用的出击节点。设计=云舒赫
    for k in ('sorc_school', 'inc_faith', 'lean'):
        src = next(x for x in U.nodes if x['id'] == 'ut_' + k)
        # 1263246 (the option of the removed card 8975107) stays taken
        so_ = src['options']
        n = node(h, k, GE, src['name'], ['kit'], src['desc'], src['type'], opts=[(o['name'], '', 'n') for o in so_], icon=src.get('icon'))
        for o, so in zip(n['options'], so_, strict=True):
            o.update({x: so[x] for x in ('desc', 'icon', 'start', 'cost') if x in so})
        out.append(n)
    # 初始武器: the hero's own (free, in hand while nothing is picked), then the pool (hero-flagged copies)
    wopts = [(own_name, '', 'w')] + [(OPT_NAME.get((h, o), o), '', 'w') for o in s['pool']]
    n = node(h, 'weapon', GE, '初始武器', ['kit'], '', 'pick1', opts=wopts)
    n['default'] = True
    for k, o in enumerate(n['options']):
        if k == 0:
            wid, cat = own_id, own_cat
            view = weapon_view(own_id, 1, WN[own_id])
            head = f'{tc.HEROES[h].name}原本的武器'
        elif s['pool'][k - 1] in SKIN_WEAPONS:
            opt = s['pool'][k - 1]
            sw = SKIN_WEAPONS[opt]
            wid, cat = sw['id'], CAT[opt]
            view = weapon_view(sw['source'], 1, sw['name']) | {'icon': sw['icon']}
            head = f'出击时的武器改为{o["name"]}'
        else:
            opt = s['pool'][k - 1]
            cat = CAT.get(opt, opt)
            wid = copy_of(opt, False)
            view = opt_view(opt, 1)
            head = f'出击时的武器改为{o["name"]}'
        n_ash = sum(cat in v[1] for v in COMPAT.values())
        o['desc'] = U.card(head, [f'可选择的战技={n_ash}种' if n_ash else '无法更换战技'])
        o['gives'] = ['W' + cat]
        o['view'] = view
        o['icon'] = view['icon']
        o['gearId'] = [U.GEAR_RIGHT, wid]
        o['cost'] = 0 if (k == 0 or s['pool'][k - 1] in SKIN_WEAPONS) else U.KIT_COST['weapon']
    out.append(n)
    # 额外初始武器
    n = node(h, 'extra', GE, '额外初始武器', ['weapon'], '', 'pick1', opts=[(o, '', 'n') for o in s['extra']])
    for o in n['options']:
        wid = copy_of(o['name'], True)
        o['gives'] = [o['name']] if o['name'] in ('手杖', '圣印记') else []
        o['view'] = opt_view(o['name'], 2)
        o['icon'] = o['view']['icon']
        o['gearId'] = [U.GEAR_EXTRA, wid]
        o['desc'] = f'出击时额外携带{o["name"]}' + ('\n· 可选择魔法' if o['name'] == '手杖' else '\n· 可选择祷告' if o['name'] == '圣印记' and not s.get('seal') else '')
        o['cost'] = U.KIT_COST['extra']
    out.append(n)
    # 战技: the skills some weapon in this hero's pool can take
    ash = {sk: v for sk, v in COMPAT.items() if cats & set(v[1])}
    ash = [(sk, ash[sk]) for sk in U.keep_order(f'h{h}_ash', list(ash), key=lambda sk: ash[sk][0])]   # sun1123: new ones last
    ash.sort(key=lambda kv: kv[0] in ASH_1128)   # 1128: after the sun1123 ones (406 would sort before 水鸟乱舞 1028)
    if ash:
        n = node(h, 'ash', GE, '战技', ['weapon'], '', 'pick1', opts=[(sk, '', 'r') for sk, _ in ash])
        for o, (sk, (aid, cs)) in zip(n['options'], ash):
            ws = [c for c in cs if c in cats]
            o['needs'], o['why'] = ['W' + c for c in ws], f'需要{U.names(ws)}'
            o['desc'] = U.card(f'出击时，武器战技改为“{sk}”', [U.weapons_row(ws)])
            o['view'] = {'role': 3, 'art': sk, 'artIcon': ART_ICON[sk]}
            o['icon'] = ART_ICON[sk]
            o['gearId'] = [U.GEAR_ART, aid]
            if ('ash', sk) in START_OF:
                o['start'] = START_OF[('ash', sk)]
            o['cost'] = U.KIT_COST['ash']
        out.append(n)
    # 武器附加, 潜在能力: the same rows as 送葬者's
    for k in ('affix', 'latent'):
        src = next(x for x in U.nodes if x['id'] == 'ut_' + k)
        n = node(h, k, GE, src['name'], ['weapon'], '', src['type'], opts=[(o['name'], '', 'r') for o in src['options']], icon=src.get('icon'))
        for o, so in zip(n['options'], src['options']):
            o.update({x: so[x] for x in ('desc', 'icon', 'start', 'cost') if x in so})
        out.append(n)
    # 魔法 (needs the extra 手杖), 祷告 (her own seal like 送葬者's, or the extra 圣印记: then written on it like 魔法)
    # v23  a hero whose own weapon is the 手杖 (隐士) changes its sorcery
    # through a copy of the relic's 2128 row (START_SORC + k): the game puts a 2128 spell on the first catalyst = that staff, and
    # restores it there after GearApply, so a written spell (gearId) would not stay. Needs her own staff in hand.
    if own_cat == '手杖':
        n = node(h, 'sorc', GE, '魔法', ['weapon'], '', 'pick1', opts=[(x, '', 'r') for x in U.SORC])
        for k, o in enumerate(n['options']):
            o['needs'], o['why'] = ['W手杖'], '需要手杖'
            o['desc'] = f'出击时，手杖的魔法改为“{o["name"]}”'
            o['view'] = U.weapon_view('手杖', 4) | {'art': o['name'], 'artIcon': U.GEAR['spells'][o['name']]}
            o['icon'] = o['view']['artIcon']
            o['start'] = START_SORC + k
            o['cost'] = U.KIT_COST['sorc']
            rel = U.RELIC['start'][o['name']]   # a spell with no relic of its own = a copy with its startMagicId
            PICK_ROWS.append({'id': o['start'], 'relic': rel['sp'], 'node': 'sorc', 'name': o['name'], 'hero': h}
                             | ({'magic': rel['target'], 'from': rel['from']} if 'from' in rel else {}))
        out.append(n)
    if '手杖' in s['extra']:
        n = node(h, 'sorc', GE, '魔法', ['extra'], '', 'pick1', opts=[(x, '', 'r') for x in U.SORC])
        for o in n['options']:
            o['needs'], o['why'] = ['手杖'], '需要手杖'
            o['desc'] = f'出击时，手杖的魔法改为“{o["name"]}”'
            o['view'] = U.weapon_view('手杖', 4) | {'art': o['name'], 'artIcon': U.GEAR['spells'][o['name']]}
            o['icon'] = o['view']['artIcon']
            o['gearId'] = [U.GEAR_MAGIC, U.RELIC['start'][o['name']]['target']]
            o['cost'] = U.KIT_COST['sorc']
        out.append(n)
    if seal:
        own_seal = bool(s.get('seal'))
        n = node(h, 'inc', GE, '祷告', ['kit'] if own_seal else ['extra'], '', 'pick1', opts=[(x, '', 'r') for x in U.INC])
        for o in n['options']:
            o['desc'] = f'出击时，圣印记的祷告改为“{o["name"]}”'
            o['view'] = U.weapon_view('圣印记', 4) | {'art': o['name'], 'artIcon': U.GEAR['spells'][o['name']]}
            o['icon'] = o['view']['artIcon']
            if own_seal:   # the game's 2128 relic copy puts it on the first catalyst = her seal
                o['start'] = START_OF[('inc', o['name'])]
            else:
                o['needs'], o['why'] = ['圣印记'], '需要圣印记'
                o['gearId'] = [U.GEAR_MAGIC, U.RELIC['start'][o['name']]['target']]
            o['cost'] = U.KIT_COST['inc']
        out.append(n)
    # 携带道具: the same rows as 送葬者's
    out.append(node(h, 'carry', GE, '携带道具', ['kit'], '', 'info'))
    for k in U.CARRY_ICON_NODES:
        src = next(x for x in U.nodes if x['id'] == 'ut_' + k)
        n = node(h, k, GE, src['name'], ['carry'], src['desc'], 'pickN', opts=[(o['name'], '', 'r') for o in src['options']], icon=src.get('icon'))
        for o, so in zip(n['options'], src['options']):
            o.update({x: so[x] for x in ('desc', 'icon', 'start', 'cost') if x in so})
        out.append(n)
    for n in out:   # the kit nodes' glyphs and cards (as 送葬者's)
        k = n['id'].split('_', 1)[1]
        if k in U.KIT_ICON:
            n['icon'] = U.KIT_GLYPH.get(k) or f'C400{U.KIT_ICON[k]:02d}'
        if k in U.COPY and not n['desc']:
            n['desc'] = U.card(*U.COPY[k])
        if k == 'inc' and not s.get('seal'):
            n['desc'] = U.card('改变出击时圣印记的祷告', ['需要圣印记'])
    return out


def exec_tree(h):
    x = tc.HEROES[h]
    nodes = [node(h, 'skill', SK, '技艺', [], '', 'form', opts=[(a, b, 'h') for a, b in EXEC_FORMS], icon=f'T{h}'),
             node(h, 'sense', AB, '能力', [], '', 'form', opts=[(a, b, 'h') for a, b in EXEC_PASS], icon=f'E{h}')]
    nodes[0]['options'][1]['fx'] = EXEC_MARK['skill']
    for k, ic in enumerate(EXEC_FORM_ICON):
        if ic: nodes[0]['options'][k]['icon'] = ic
    nodes[1]['options'][1]['fx'] = EXEC_MARK['pass']
    for i, br, name, need, cost, sp, text, more in EXEC_NODES:
        par = [EXEC_UNDER[i]] if i in EXEC_UNDER else ['ult'] if br == UL else ['skill' if br == SK else 'sense']
        n = node(h, i, br, name, par, U.card(text, more), 'key' if cost == 3 else 'normal', cost, icon=EXEC_ICON[i])
        if need:
            n[{'form': 'onlyForm', 'ult': 'onlyUlt', 'pass': 'onlyPass'}[need[0]]] = [need[1]]
        n['ae'] = -sp
        NODE_FX.append((h, n['id'], n['ae']))
        nodes.append(n)
    nodes += kit(h)
    return {'name': x.name, 'idea': '玛莲妮亚并进执行者树，技艺、绝招、能力各自二选一', 'ults': EXEC_ULTS, 'nodes': nodes}


def hero_tree(h):
    if h == 7:
        return exec_tree(h)
    x = tc.HEROES[h]
    old = OLD['heroes'][h]
    assert old['name'] == x.name
    nodes = [node(h, 'skill', SK, x.skill[0], [], U.card(x.skill[1], ROOT[h][0]), 'info', icon=f'T{h}'),
             node(h, 'sense', AB, x.passive[0], [], U.card(x.passive[1], ROOT[h][2]), 'info', icon=f'E{h}')]
    used = {SK: False, AB: False}
    for spec in NODES[h]:
        i, br, name, ae, cost = spec[:5]
        o = spec[5] if len(spec) > 5 else {}
        if 'text' in o:   # a node of ours words itself; r66: all do (送葬者's way: main sentence + key=value lines)
            text, more = o['text'], o.get('more') or []
        else:
            text, more = RELIC_TEXT[ae]
            more = [more] if more and more != text else []
        par = [o['under']] if 'under' in o else ['ult'] if br == UL else ['skill' if br == SK else 'sense']
        n = node(h, i, br, name, par, U.card(text, more), o.get('type') or ('key' if cost == 3 else 'normal'), cost, icon=o.get('icon'))
        n['ae'] = -o['sp'] if 'sp' in o else ae
        if o.get('dir'):   # g1: the direction it belongs to (HERO_DIRS)
            n['dir'] = o['dir']
        NODE_FX.append((h, n['id'], n['ae']))
        nodes.append(n)
        used[br] = used.get(br, False) or br in used
    nodes += kit(h)
    ults = [dict(u, desc=U.card(u['desc'], ROOT[h][1])) for u in old['ults'] if u['kind'] == 'own']
    out = {'name': x.name, 'idea': '出击支＋英雄遗物节点', 'ults': ults, 'nodes': nodes}
    if h in HERO_DIRS:   # g1: the redesigned heroes' directions (the map's list), as 送葬者's DIR_INFO
        out['dirs'] = [{'name': a, 'desc': U.card(b, c)} for a, b, c in HERO_DIRS[h]]
        out['idea'] = HERO_IDEA[h]
    return out


heroes = [hero_tree(h) for h in range(9)] + [U.hero]
for opt, cid in FIXED_COPY.items():
    assert not any(c['id'] == cid for c in NEW_COPIES)
    NEW_COPIES.append({'id': cid, 'source': PLAIN[opt], 'hero': True, 'opt': opt, 'name': copy_name(opt)})
# sun1123: 太阳纹盾 (額外, no hero flag), after 12870000; heroes_reg / reg/sun1123 put the model, 无战技 and the icon on it
_sun = U.SUN['太阳纹盾']
NEW_COPIES.append({'id': _sun['id'], 'source': _sun['source'], 'hero': False, 'opt': '太阳纹盾', 'name': copy_name('太阳纹盾'),
                   'set': {'equipModelId': _sun['model'], 'swordArtsParamId': _sun['art'], 'iconId': _sun['icon']}})
for opt, cid in EXTRA_FIXED.items():
    assert not any(c['id'] == cid for c in NEW_COPIES)
    NEW_COPIES.append({'id': cid, 'source': PLAIN[opt], 'hero': False, 'opt': opt, 'name': copy_name(opt)})
NODE_FX += [(9, n['id'], n['ae']) for n in U.hero['nodes'] if n.get('ae')]   # v20: 送葬者 无尽葬仪 (tree_ut NODE_SP)
data = {'version': 1, 'heroes': heroes}
D = W / 'data'
(D / 'hero_trees.json').write_text(json.dumps(data, ensure_ascii=False, indent=1), encoding='utf-8')
(D / 'start-rows.json').write_text(json.dumps({'rows': PICK_ROWS, 'heroStatus': HERO_STATUS_ROWS, 'latentFrom': U.START_LATENT,
                                               'latentRelic': U.LATENT_RELIC, 'nodeFx': NODE_FX,
                                               'ownWeapon': OWN_WEAPON}, ensure_ascii=False, indent=0), encoding='utf-8')
(D / 'weapon-copies.json').write_text(json.dumps(NEW_COPIES, ensure_ascii=False, indent=1), encoding='utf-8')
for h, hd in enumerate(heroes):
    from collections import Counter
    print(hd['name'], len(hd['nodes']), dict(Counter(n['branch'] for n in hd['nodes'])))
print('copies', [(c['id'], c['opt'], c['source'], c['hero']) for c in NEW_COPIES])
print('class rows', len([r for r in PICK_ROWS if r['node'] == 'class']), 'hero status', len(HERO_STATUS_ROWS), 'node fx', len(NODE_FX))
