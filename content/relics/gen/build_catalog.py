# 遗物实装目录生成器。
# 输入：r21-lines.json（词条、品阶、数值）、原生映射（武器大类、变体名）、全量 SpEffect 导出（模板与链）。
# 输出（out/）：relic_catalog.json（总表）、reg-config.json（regulation 新行）、RelicCatalog.generated.h（Core）、
#              relic_catalog.generated.h（Abyss 界面）、summary.txt。
# 用法：py -3 gen/build_catalog.py [--base 89790000]
import json, re, sys, itertools, math
from pathlib import Path
from collections import OrderedDict, defaultdict

HERE = Path(__file__).resolve().parent


POOL_OFF = {'NF-halberd-charge-whirlwind', 'NF-ultimate-team-heal', 'NF-backstab-stealth',                     # 角色专属（进树）
            'NF-item-support', 'NF-regain', 'NF-team-stamina', 'NF-combo-fp'}  # 局内能力卡 (NF14)
# 命中回精力＋周围我方精力恢复（＋自己）合并、放回池子；命中回专注＋连续攻击回血／回专注并进命中回血（NF-hit-hp）
POOL_OFF |= {'NF-hit-fp'}
POOL_OFF |= {'NF-7012300'}   # merged into NF-7012200 (低血减伤 fixed 24)
# the other way round - 血量偏低时，提升减伤率 (NF-7012300, 20 % per copy) back in, its regen went to 持续恢复血量,
# so the two-in-one NF-7012200 leaves the pool
POOL_OFF -= {'NF-7012300'}
POOL_OFF |= {'NF-7012200'}
POOL_OFF -= {'NF-item-support'}   # 圣杯瓶援护重做（graded.py），放回池子，不分级


# lines whose source AttachEffect sits only in the in-run weapon
# tables (AttachEffectTableParam 5010xxxxx, reached by no real relic row), and lines with almost no use
POOL_OFF |= {'NF-8450000', 'NF-8610300', 'NF-8620000', 'NF-8630100', 'NF-8630200', 'NF-8690000', 'NF-low-threat',
             'NF-timed-glintblades', 'NF-walking-attack', 'NF-8140000', 'NF-8220000', 'NF-8300000', 'NF-8320000',
             'NF-8320100', 'NF-8320300', 'NF-8320400', 'NF-8330200', 'NF-8330400', 'NF-8330900', 'NF-8340000',
             'NF-8340100', 'NF-8610700', 'NF-8620100', 'NF-8652000', 'NF-8660000', 'NF-8670000', 'NF-8670100',
             'NF-sprint-roll-attack'}                                                                          # 局内武器

POOL_OFF |= {'NF-6160000', 'NF-7030700', 'NF-7260700', 'NF-weapon-find-bias',
             'NF-6035100', 'NF-7043000'}                                                                       # 用处太小
# the stronghold lines start at 品阶 I
GRADES_FROM_I = {'NF-outpost-growth', 'NF-outpost-health-growth', 'NF-outpost-resource-growth', 'NF-outpost-stamina-growth',
                 'NF-outpost-status-growth'}


# than a plain number move to 特色 (still legal as a number on relics that already have them); 出血连锁 = 送葬者树的血海
POOL_OFF |= {'NF-bleed-chain'}

# （起始行 1262350～1262395，10 种）。逐条比对过树的节点：其余进树的（戟风、守护之愈、背刺隐身、潜在能力、出击战技／魔法／
# 祷告／携带、转职）早已不在池里
POOL_OFF |= {'NF-7120000'}
# 原版赐福余光只在全员倒地（单人：死亡、且单人自动复活用过）时
# 由 common 1180／1181 触发；Core 在本人濒死时就挂 540150，联机会把次数花在队友能救的倒地上，单人和原版单人复活同时触发
POOL_OFF |= {'NF-auto-revive'}
# v31kMMV 改前就在遗物池，放回，照强化魔法与祷告（常驻攻击）
POOL_OFF -= {'NF-8340000'}
# 血量偏低时，提升攻击力放进池子（有条件攻击，相加；行在号段最后，见文末）
POOL_OFF -= {'NF-8660000'}


POOL_OFF |= {'NF-guard-heal', 'NF-10002'}
POOL_OFF -= {'NF-8220000', 'NF-8652000'}
TO_FUNC_V51 = {'NF-guard-heal'}   # was legal as a number partner; old relics keep it there (slots stay 3)
TO_FUNC_V51 |= {'NF-7012200'}   # the same for the old two-in-one low-HP line
# v17NF-7260900 改成任意异常，放回池子
#
TO_FUNC = {'NF-10001', 'NF-10002', 'NF-6600000', 'NF-7035800', 'NF-7037600', 'NF-7037700',
           'NF-7150000', 'NF-ultimate-full-attack', 'NF-7080000', 'NF-7006000',                               # 红
           'NF-7012300', 'NF-knockback-defense', 'NF-skill-cooldown-defense', 'NF-three-shields-hp',          # 绿
           'NF-three-catalysts-fp'}                                                                             # 蓝
# Event-triggered buffs such as 受到攻击时, 切换武器时 and 绝招量表满时 were outside the pool when
# slots were assigned. Move them from the numeric slot to the function slot.
TO_FUNC |= {'NF-ultimate-attack', 'NF-finisher-attack', 'NF-self-prayer-attack',                                # 红
            'NF-ultimate-max-hp'}                                                                               # 绿
# every pool 特色 without an attack
# budget is also legal as a number (slots 3), so Core can roll it as the partner of an attack number. These stay 特色-only:
# the 据点 quests (one per run counts), the attack-ish ones without a budget, the shop lines and the 锻造 quest.
PAIR_OFF = {'NF-outpost-growth', 'NF-outpost-health-growth', 'NF-outpost-resource-growth', 'NF-outpost-stamina-growth',
            'NF-outpost-status-growth', 'NF-7035700', 'NF-ally-down-buff', 'NF-shop-more', 'NF-shop-free-refresh', 'NQ-forge-road'}
PAIR_OFF |= {'NF-merchant-quest'}   # a shop quest, 特色-only like the shop lines
CURSES = ('NF-curse-rot-kin', 'NF-curse-blood', 'NF-curse-frost', 'NF-curse-sleep', 'NF-curse-madness')   # 自身异常诅咒
PAIR_OFF |= set(CURSES)   # a cost and a payoff, never a number partner
PAIR_OFF |= {'NQ-jiahao-road'}   # a quest, 特色-only like 锻造之路
NUM_COLOUR = 4

# (减伤率, 专注值消耗, 技艺冷却, 强韧度) stay per copy so they never reach 100%.
SUM_LATE = ('fp', 'st', 'flask', 'spell_time', 'ult')
SUM_LAST = ('atk_shoot',)   # axes added, allocated at the very end so no earlier id moves
THREE_STAT = ('NF-three-shields-hp', 'NF-three-catalysts-fp')   # flat attribute points, not percents
IMPL = HERE.parent
W = IMPL
OUT = IMPL / 'out'
OUT.mkdir(exist_ok=True)

BASE = 89790000
for i, a in enumerate(sys.argv):
    if a == '--base': BASE = int(sys.argv[i + 1])

r21 = json.loads((W / 'design/r21-lines.json').read_text('utf-8'))
ov = json.loads((W / 'design/mapping.json').read_text('utf-8'))
SP = {}
for line in open(W / 'data/v42-sp-compact.jsonl', encoding='utf-8'):
    r = json.loads(line); SP[r['id']] = r
B48 = json.load(open(IMPL / 'data/v48-sp.json', encoding='utf-8'))
BASEF = B48['base']
SP48 = {int(k): v for k, v in B48['rows'].items()}
AE = {int(k): v for k, v in json.load(open(IMPL / 'data/v48-ae.json', encoding='utf-8'))['rows'].items()}
names = json.loads((W / 'data/variant-names.json').read_text('utf-8'))
VNAME = {i: names.get(str(i), '') for i in ov['variantIds']}

def fields(i):
    """Row fields as the current package has them (where exported, else)."""
    if i in SP48: return dict(SP48[i]['f'])
    if i in SP: return dict(SP[i]['f'])
    raise KeyError(i)
def rowname(i):
    if i in SP48: return SP48[i].get('name', '')
    return SP.get(i, {}).get('name', '')

COLOUR = {'红': 0, '蓝': 1, '黄': 2, '绿': 3}
ATK = ['physicsAttackRate', 'magicAttackRate', 'fireAttackRate', 'thunderAttackRate', 'darkAttackRate']
ELEM_ATK = ATK[1:]
PHYS_CUT = ['slashDamageCutRate', 'blowDamageCutRate', 'thrustDamageCutRate', 'neutralDamageCutRate']
ELEM_CUT = ['magicDamageCutRate', 'fireDamageCutRate', 'thunderDamageCutRate', 'darkDamageCutRate']
RESIST = ['changePoisonResistPoint', 'changeDiseaseResistPoint', 'changeBloodResistPoint', 'changeCurseResistPoint',
          'changeFreezeResistPoint', 'changeSleepResistPoint', 'changeMadnessResistPoint']
INFLICT = ['poisonInflictRate', 'diseaseInflictRate', 'bloodInflictRate', 'curseInflictRate', 'frostInflictRate',
           'sleepInflictRate', 'madnessInflictRate']
FPCOST = ['artsConsumptionRate', 'magicConsumptionRate', 'shamanConsumptionRate', 'miracleConsumptionRate', 'goodsConsumptionRate']

# ---------------------------------------------------------------- axes
# kind 'sum': one row per reachable total (same kind adds); 'copy': rows per (grade, copy) so the game multiplies / adds them.
# value(v) -> {field: value}; v is the line's percent / points at that grade (sum axes: the total).
def up(fs): return lambda v: {f: round(1 + v / 100, 6) for f in fs}
def down(fs): return lambda v: {f: round(1 - v / 100, 6) for f in fs}
def pts(fs): return lambda v: {f: int(round(v)) for f in fs}
AXES = OrderedDict()
def axis(key, kind, template, fn, clear=None, cap=None, label=''):
    AXES[key] = dict(key=key, kind=kind, template=template, fn=fn, clear=clear or {}, cap=cap, label=label)
PLAIN = {'stateInfo': 0, 'spCategory': 10, 'wepTypeTrigger': 1, 'wepTypeTriggerCount': 0, 'iconId': -1,
         'displayIconForPermamentEffect': 0, 'spEffectTextId_1': -1}
axis('atk_phys', 'sum', 7001400, up(['physicsAttackRate']), label='物理攻击力')
axis('atk_elem', 'sum', 7610800, up(ELEM_ATK), label='属性攻击力')
axis('atk_spell', 'sum', 7611200, up(ATK), label='魔法与祷告')
axis('atk_shoot', 'sum', 8340000, up(ATK), label='射击')   # 原生 8340000 带标签 105／113／118
axis('atk_ailment', 'sum', 18530015, up(INFLICT), label='异常状态累积')
axis('hp', 'sum', 7610400, up(['maxHpRate']), label='血量上限')
axis('rain', 'sum', 7610400, down(['rainDamageCorrection']), clear={'maxHpRate': 1}, cap=70, label='黑夜雨')
axis('fp', 'copy', 7610500, up(['maxMpRate']), label='专注值上限')
axis('st', 'copy', 7610600, up(['maxStaminaRate']), label='精力上限')
axis('fpcost', 'copy', 7610700, down(FPCOST), label='专注值消耗')
axis('dr_phys', 'copy', 7006200, down(PHYS_CUT), label='物理减伤率')
axis('dr_elem', 'copy', 7006300, down(ELEM_CUT), label='属性减伤率')
axis('dr_all', 'copy', 7006200, down(PHYS_CUT + ELEM_CUT), label='减伤率')
axis('resist', 'copy', 7003000, pts(RESIST), label='抵抗力')
axis('flask', 'copy', 7611400, up(['changeHpEstusFlaskCorrectRate']), label='圣杯瓶恢复量')
axis('cooldown', 'copy', 7000800, down(['characterSkillCooldownReduction']), label='技艺冷却')
axis('poise', 'copy', 7001000, down(['toughnessDamageCutRate']), label='强韧度')
axis('spell_time', 'copy', 7006400, up(['extendLifeRate']), label='有效时间')
axis('guard_break', 'copy', 8140000, up(['staminaAttackRate']), label='瓦解防御')
axis('guard', 'copy', 8220000, down(['guardStaminaMult']), label='防御强度')
axis('ult', 'copy', 7000900, up(['ultimateArtGaugeRate', 'ultimateArtGaugeChargeRate']), label='绝招量表')
# attribute points, copies add up; rows at the band end (block)
axis('vig', 'sum', 7000000, pts(['addLifeForceStatus']), label='生命力')
axis('end', 'sum', 7000200, pts(['addEndureStatus']), label='耐力')
axis('mnd', 'sum', 7000100, pts(['addWillpowerStatus']), label='集中力')
V61_AXES = ('vig', 'end', 'mnd')

# weapon classes: 〈武器大类〉 = classes that have native attack templates (members' wepType from 8160000+)
CLASSES = []
WT = {}   # native type name -> wepType number
for m in ov['weaponTypeMappings']:
    for sv in m['sourceVariants']:
        if sv['template'] == 'weapon_attack':
            WT[m['nativeType']] = fields(sv['nativeSpIds'][0])['triggerOnWepType']
FIND = {}  # native type name -> find-bias SpEffect
for m in ov['weaponTypeMappings']:
    for sv in m['sourceVariants']:
        if sv['template'] == 'weapon_find_bias': FIND[m['nativeType']] = sv['nativeSpIds']
for c in ov['weaponClasses']:
    CLASSES.append(dict(id=c['classId'], label=c['label'], members=c['nativeMembers'],
                        attack=bool(c['firstVersionTemplateCoverage']['weapon_attack']),
                        wep=[WT[n] for n in c['nativeMembers'] if n in WT]))
ATK_CLASSES = [c for c in CLASSES if c['attack']]
for c in ATK_CLASSES:
    for t in c['wep']:
        axis(f'atk_class_{t}', 'sum', 8160000, up(ATK), clear={'triggerOnWepType': t}, label=c['label'])
SHIELD_TYPES = [65, 67, 69]; CATALYST_TYPES = [57, 61]
# 三件：原生 stateInfo 2100 行（wepTypeTrigger＝类型、Count 3，只数同一精确类型），按类型每个合计一行（同种多件相加；

THREE = {}
for m in ov['weaponTypeMappings']:
    for sv in m['sourceVariants']:
        if sv['template'] == 'three_weapon_attack' and m['nativeType'] in WT: THREE[WT[m['nativeType']]] = sv['nativeSpIds'][0]
for c in ATK_CLASSES:
    for t in c['wep']:
        axis(f'c3_{t}', 'sum', THREE[t], up(ATK), label='三件' + c['label'])
for t, src in zip(SHIELD_TYPES, (7082700, 7082800, 7082900)):
    axis(f'sh3_{t}', 'copy', src, pts(['addLifeForceStatus']), label='三面盾')
for t, src in zip(CATALYST_TYPES, (7082500, 7082600)):
    axis(f'ca3_{t}', 'copy', src, pts(['addWillpowerStatus']), label='三件法器')
# v31lMMV 新武器类并进大类（反手剑 92、轻大剑 93、大刀 94 → 刀剑类，兽爪 95 → 拳爪类），弓弩类补上原版没有
# 词条的大弓 53、弩 55、弩炮 56，突刺盾 90 算盾（三面盾）。照原生模板复制、只改类型号（MMV 自己的 8162600／8979501／7083100／8979502／8979505
# 也是这样认的）；轴排到号段最后（SUM_LAST），旧号不动
EXTRA_WEP = {'刀剑类': [(92, '反手剑'), (93, '轻大剑'), (94, '大刀')], '拳爪类': [(95, '兽爪')], '弓弩类': [(53, None), (55, None), (56, None)]}
for c in ATK_CLASSES:
    for t, nm in EXTRA_WEP.get(c['label'], ()):
        assert t not in c['wep'], t
        ref = c['wep'][0]
        c['wep'].append(t)
        if nm: c['members'] = list(c['members']) + [nm]
        axis(f'atk_class_{t}', 'sum', 8160000, up(ATK), clear={'triggerOnWepType': t}, label=c['label'])
        axis(f'c3_{t}', 'sum', THREE[ref], up(ATK), clear={'wepTypeTrigger': t}, label='三件' + c['label'])
        SUM_LAST += (f'atk_class_{t}', f'c3_{t}')
assert set(EXTRA_WEP) <= {c['label'] for c in ATK_CLASSES}
SHIELD_TYPES.append(90)
axis('sh3_90', 'copy', 7082700, pts(['addLifeForceStatus']), clear={'wepTypeTrigger': 90}, label='三面盾')
SUM_LAST += ('sh3_90',)
for c in CLASSES:
    if c['label'] == '盾类': c['members'] = list(c['members']) + ['突刺盾']
# 近战按掉落量分五类
# ＋弓弩。短兵类＝短剑、拳头、钩爪、兽爪、格斗术 88、软鞭、香水瓶 89；刀剑类只剩单手的直剑、刺剑、曲剑、刀、反手剑；大剑类＝大剑、特大剑、

# 每种武器自己的轴（行）一个不动，只换各类挂哪些轴；格斗术／香水瓶以前不在任何大类，它们的轴在文末 新分配
# （NightreignRelicWeaponTypeFilter.dll 也要认 88／89）。新顺序：短兵、刀剑、大剑、斧槌、长柄、弓弩、法器、盾、火把。
# 存档和 settings.ini 照旧写原来的类编号（V66_FROM_STORED／V66_TO_STORED，emit_cpp 写进两份目录头）：旧拳爪 3、旧软鞭 4 → 短兵，
# 旧刀剑 0 → 刀剑（单手），新的大剑类写 9；旧遗物读进来直接换算，回到旧版也不会把大剑认成别的类（旧版看到 9 只当非常规）。
V66_TYPES = {88: '格斗术', 89: '香水瓶'}
_wt66 = dict(WT); _wt66.update({'反手剑': 92, '轻大剑': 93, '大刀': 94, '兽爪': 95, '格斗术': 88, '香水瓶': 89})
_old66 = {c['label']: c for c in CLASSES}
_old_types66 = {t for c in CLASSES if c['attack'] for t in c['wep']}
def _cls66(cid, label, members):
    return dict(id=cid, label=label, members=list(members), attack=True, wep=[_wt66[n] for n in members])
_new66 = [_cls66('WC-short', '短兵类', ['短剑', '拳头', '钩爪', '兽爪', '格斗术', '软鞭', '香水瓶']),
          _cls66('WC-blade', '刀剑类', ['直剑', '刺剑', '曲剑', '刀', '反手剑']),
          _cls66('WC-great-blade', '大剑类', ['大剑', '特大剑', '重刺剑', '大曲剑', '双头剑', '轻大剑', '大刀']),
          _old66['斧槌与连枷类'], _old66['长柄重兵类'], _old66['弓弩类']]
_t66 = [t for c in _new66 for t in c['wep']]
assert len(_t66) == len(set(_t66)) and set(_t66) == _old_types66 | set(V66_TYPES), sorted(set(_t66) ^ (_old_types66 | set(V66_TYPES)))
V66_OLD_ORDER = [c['label'] for c in CLASSES]
CLASSES = _new66 + [c for c in CLASSES if not c['attack']]
ATK_CLASSES = [c for c in CLASSES if c['attack']]
assert V66_OLD_ORDER == ['刀剑类', '斧槌与连枷类', '长柄重兵类', '拳爪类', '软鞭类', '弓弩类', '法器类', '盾类', '火把类'], V66_OLD_ORDER
V66_FROM_STORED = [1, 3, 4, 0, 0, 5, 6, 7, 8, 2]   # file / settings.ini number -> catalog variant (9 = 大剑类, new)
V66_TO_STORED = [3, 0, 9, 1, 2, 5, 6, 7, 8]        # catalog variant -> the number written
V66_STORED_FIDS = ('NF-7330000', 'NF-7080000', 'NF-weapon-find-bias')
assert all(V66_FROM_STORED[s] == v for v, s in enumerate(V66_TO_STORED)) and [c['label'] for c in CLASSES][:6] == ['短兵类', '刀剑类', '大剑类', '斧槌与连枷类', '长柄重兵类', '弓弩类']

# ---------------------------------------------------------------- per-line recipes
X = lambda why: dict(type='none', why=why)                       # not in the pools yet
N = lambda *sp: dict(type='native', variants=[('', {g: list(sp) for g in range(1, 7)})])
def NG(lo, hi=None, mid=None):                                  # native fallback with grade steps
    hi = hi or lo; mid = mid or lo
    return dict(type='native', variants=[('', {1: lo, 2: lo, 3: mid, 4: mid, 5: hi, 6: hi})])
def NV(pairs):                                                   # 〈〉 variants
    return dict(type='native', variants=[(lab, {g: list(sp) for g in range(1, 7)}) for lab, sp in pairs])
A = lambda ax: dict(type='axis', axis=ax)
C = lambda *roots: dict(type='cond', roots=list(roots))
K = lambda mech, **kw: dict(type='core', mech=mech, **kw)

def vlabel(ae, strip):
    n = VNAME.get(ae, '')
    for s in strip: n = n.replace(s, '')
    return n.strip('，、 ')

# 自身异常诅咒 (r21_data): the rows sit at the band end (文末); their ids are fixed here so SPEC can name them

JIAHAO_MARK = 89798478
CURSE_BASE = 89798238
CURSE_AIL = [('中毒', 6820002), ('猩红腐败', 6820102), ('冻伤', 6820202), ('出血', 6820302), ('发狂', 6820402), ('催眠', 6820502)]   # 深夜诅咒的累积行
def curse_cost(k): return CURSE_BASE + 3 * k   # A (Core keeps it on), A + 1 (waits for damage), A + 2 (0.1 s, puts the buildup on)
CURSE_ROW = {n: CURSE_BASE + 3 * len(CURSE_AIL) + i for i, n in enumerate(
    ('poison_spawn', 'rot_tick', 'rot_spawn', 'rot_vfx', 'bleed_buff', 'frost1', 'frost2', 'sleep_spawn', 'sleep_regen', 'howl',
     'howl_buff'))}   # 'howl' (the id Core puts on) became the 1.5 s howl look, which puts 'howl_buff' on
CURSE_N = 3 * len(CURSE_AIL) + len(CURSE_ROW)
SPEC = {
    # 特色
    # 据点: Core counts the clears (A 任意 30 层, B 大教堂／锻造村, D 大型营地／沼泽, E 要塞／遗迹, 10 层); C = the native
    # tower marker (common 1403 pushes 专注／卢恩／发现力 together)
    'NF-outpost-growth': K('outpost', which=0), 'NF-outpost-health-growth': K('outpost', which=1),
    'NF-outpost-resource-growth': N(7060101), 'NF-outpost-status-growth': K('outpost', which=2),
    'NF-outpost-stamina-growth': K('outpost', which=3),
    'NF-6030600': N(7030600, 7036100), 'NF-6090000': N(7090000), 'NF-6160000': N(7160000), 'NF-7012200': N(7012200),
    'NF-7030700': N(7030700), 'NF-7035700': N(7035700, 7035900), 'NF-7050100': N(7050100, 7050200, 7050300),
    'NF-7120000': K('sortie2101', variants=[(i, 7120000 + 100 * i) for i in range(7)]),
    'NF-7260700': N(7260702), 'NF-7260900': N(7260900), 'NF-8450000': N(8450000),
    'NF-8610300': NV([(None, [8610300 + 100 * i]) for i in range(4)]),
    'NF-8620000': N(8620000), 'NF-8630100': N(8630100),
    'NF-8630200': 'VARIANTS', 'NF-8690000': 'VARIANTS',
    'NF-attack-negation': N(7037800), 'NF-backstab-stealth': N(9200002),
    'NF-combo-fp': N(7036000), 'NF-critical-cycle': NG([7030800, 7031900, 7035100], [7030810, 7031900, 7035100]),   # +精力
    'NF-damage-trigger-rot-enchant': NG([7170100, 7170105, 7005600], [7170100, 7170105, 7005602], [7170100, 7170105, 7005601]),   # +夺回血
    'NF-fp-rest-madness': NG([7035400, 7035500, 7260702], [7035410, 7035510, 7260702]),   # 黑夜的诅咒: +周围冻伤隐身
    'NF-guard-heal': N(7036100), 'NF-halberd-charge-whirlwind': N(7011600), 'NF-hit-fp': N(8600200), 'NF-hit-hp': N(8600100),
    'NF-hit-stamina': NG([7100100], [7100110]), 'NF-item-support': NG([7010200, 7030200], [7010200, 7030210]),
    'NF-kill-heal-team': N(7090100, 8630000), 'NF-low-threat': N(8520000), 'NF-passive-fp': N(7006500), 'NF-passive-hp': N(7001100),
    # 技艺次数＋1: 7033200 only (Wylder's, no condition). Ironeye's 7270100 waits on stateInfo 2250 (7999020, Ironeye's armour
    # effect), so with both on, Ironeye got +2; one row = +1 on every hero, and copies on other relics are the same id (once)
    'NF-regain': NG([7005600], [7005602], [7005601]), 'NF-skill-charge': N(7033200),
    'NF-timed-glintblades': N(8530000), 'NF-ultimate-skill-reset': N(7500900), 'NF-ultimate-team-heal': N(7012000),
    'NF-walking-attack': NV([(None, [8460100]), (None, [8460300]), (None, [8460500])]),
    'NF-weapon-find-bias': 'FIND', 'NF-team-stamina': N(7050000), 'NQ-forge-road': N(8972433),   # the quest's own marker (QuestSystem counts team kills)
    'NF-bleed-chain': K('trigger'), 'NF-auto-revive': K('revive'), 'NF-ultimate-hit-heal': K('trigger'),
    'NF-levelup-regrant': K('item', which=0), 'NF-pickup-extra': K('item', which=1), 'NF-shop-more': K('item', which=2), 'NF-shop-free-refresh': K('item', which=3),
    # 数值
    'NF-10001': C(7032200), 'NF-10002': C(7035900), 'NF-6001400': A('atk_phys'), 'NF-6001500': A('atk_elem'),
    'NF-6002600': A('dr_elem'), 'NF-6003000': A('resist'), 'NF-6035100': N(7035100), 'NF-6040100': C(7040100),
    'NF-6040300': N(7040300, 89976100, 89976102), 'NF-6260000': C(7260000), 'NF-6260300': C(7260300), 'NF-6260400': C(7260400),   # 拆回三条
    'NF-6600000': C(7600000, 7600100, 7260802), 'NF-6610400': A('hp'), 'NF-6610500': A('fp'), 'NF-6610600': A('st'),
    'NF-6610700': A('fpcost'), 'NF-6611001': A('dr_phys'), 'NF-6611200': A('atk_spell'), 'NF-6611400': A('flask'),
    # 7006000 / 7006100 are the AttachEffect ids (no such SpEffect: the line did nothing); their passives are
    # 8300100 / 8310100 (+5% 失衡), +1 8300101 / 8310101 (+15%), +2 8300102 / 8310102 (+17.5%)
    'NF-7000800': A('cooldown'), 'NF-7001000': A('poise'), 'NF-7006400': A('spell_time'),
    'NF-7006000': NG([8300100, 8310100], [8300102, 8310102], [8300101, 8310101]),
    'NF-7006600': C(7006600), 'NF-7006700': C(7006700), 'NF-7012300': N(7012300), 'NF-7035800': C(7035800),
    'NF-7037600': C(7037600), 'NF-7037700': C(7037700, 7037701, 7037702), 'NF-7040000': C(7040000), 'NF-7040200': C(7040200),
    # NF-7037700 also puts on 7037702 (stateInfo 2209), the vanilla relic's second passive (AttachEffectParam 7037700)
    'NF-7043000': C(8380000), 'NF-7080000': 'CLASS3', 'NF-7150000': C(7150000), 'NF-7330000': 'CLASS',
    'NF-8140000': A('guard_break'), 'NF-8220000': A('guard'), 'NF-8300000': C(8300000, 8310000), 'NF-8320000': C(8320000),
    'NF-8320100': C(8320100), 'NF-8320300': C(8320300), 'NF-8320400': N(8320400), 'NF-8330200': C(8330200, 8330300),
    'NF-8330400': N(8330400), 'NF-8330900': N(8330900), 'NF-8340000': A('atk_shoot'), 'NF-8340100': C(8340100),
    'NF-8610700': N(8610700), 'NF-8620100': N(8620100), 'NF-8652000': N(8652000, 8652100), 'NF-8660000': C(8660000),
    'NF-8670000': C(8670000), 'NF-8670100': N(8670100), 'NF-economy': N(7110000, 7230000), 'NF-finisher-attack': C(7036900),
    'NF-charged-spell-guard': N(7037100), 'NF-bubble-shield': K('bubble'),
    'NF-flask-random-buff': K('flaskbuff'),
    'NF-ally-down-buff': K('allydown'),
    'NF-knockback-defense': N(7240000), 'NF-self-prayer-attack': C(7037000), 'NF-sprint-roll-attack': C(8320600),
    'NF-ultimate-attack': C(7036800), 'NF-ultimate-charge-rate': A('ult'), 'NF-ultimate-max-hp': N(7034100),
    'NF-three-shields-hp': 'SH3', 'NF-three-catalysts-fp': 'CA3',
    'NF-damage-reduction-all': A('dr_all'), 'NF-skill-ultimate-damage': 'SKILLULT', 'NF-ultimate-full-attack': K('hks370'),
    'NF-skill-cooldown-defense': K('hks369'), 'NF-ailment-buildup': A('atk_ailment'), 'NF-rain-damage': A('rain'),
    'NF-strong-foe': X('v51 段（文末）'),   # rows at the band end
    'NF-flask-charge': K('item', which=4),   # Core RelicItems.inc flask (cap +1 once a run)
    # 自身异常诅咒: the kept-on rows (cost A rows, 严霜 / 腐败雾 conditional rows); Core RelicCurse.inc does the rest
    'NF-curse-rot-kin': N(curse_cost(0), curse_cost(1), CURSE_ROW['rot_tick'], CURSE_ROW['rot_vfx']),
    'NF-curse-blood': N(curse_cost(3)), 'NF-curse-frost': N(curse_cost(2), CURSE_ROW['frost1'], CURSE_ROW['frost2']),
    'NF-curse-sleep': N(curse_cost(5)), 'NF-curse-madness': N(curse_cost(4)),
    'NF-stat-vigor': A('vig'), 'NF-stat-endurance': A('end'), 'NF-stat-mind': A('mnd'),   # rows at the band end (block)
    'NQ-jiahao-road': N(JIAHAO_MARK),   # the quest's own marker (QuestSystem.h jiahao counts parries while it or the old card is on)
    'NF-merchant-quest': K('item', which=5),   # Core RelicItems.inc merchant (地上卖武器；卖出所得卢恩 30000／50000／80000 → 卖价 ×1.3／×1.5／×2)
}

# variant names: the source AE whose passive is the variant's first row
def ae_of_sp(sp):
    for a, r in AE.items():
        if r['f'].get('passiveSpEffectId_1') == sp and a in VNAME: return a
    return None
LINES = r21['lines']
assert len(LINES) == 139   # Catalog size includes the quest, attribute, curse, support and class-specific lines.
missing = [L['id'] for L in LINES if L['id'] not in SPEC]
assert not missing, missing

def variants_from_family(fid, base_ids):
    out = []
    for sp in base_ids:
        a = ae_of_sp(sp)
        out.append((VNAME.get(a, rowname(sp)) if a else rowname(sp), [sp]))
    return out

# ---------------------------------------------------------------- row allocation
rows = []          # regulation clone ops
next_id = [BASE]
# HKS reads these ids as literals (c0000.hks RelicUltFullUpdate / relic_hks.lua), so they must not move with the catalog:
# (marker, payload) per copy k, at the ids they had previously (merge-line HKS). allocskips them.
HKS_FIXED = {
    'NF-ultimate-full-attack': [(89796080 + 16 * i, 89796088 + 16 * i) for i in range(5)],     # k = 2..6 (k = 1 is M0's pair)
    'NF-skill-cooldown-defense': [(89796160 + 16 * i, 89796168 + 16 * i) for i in range(6)],   # k = 1..6
    'NF-ultimate-attack': [(89798056 + 16 * i, 89798064 + 16 * i) for i in range(6)],          # k = 1..6
    'NF-ultimate-skill-reset': [(89798152, 89798160)],                                         # marker, sentinel
}
RESERVED = {x for v in HKS_FIXED.values() for pair in v for x in pair}
assert all(x % 8 == 0 for x in RESERVED)   # HKS numbers are float32
def alloc(n=1, align=1):
    v = next_id[0]
    while True:
        if align > 1 and v % align: v += align - v % align
        hit = [x for x in RESERVED if v <= x < v + n]
        if not hit: break
        v = max(hit) + 1
    next_id[0] = v + n
    return v
def clone(src, dst, name, over):
    f = fields(src)
    match = {k: f[k] for k in ('stateInfo', 'spCategory') if k in f}
    rows.append(dict(type='cloneMatchingRow', targetParam='SpEffectParam', sourceParam='SpEffectParam', sourceRowId=src,
                     sourceFieldMatches=match, targetRowId=dst, targetRowName=name, insertion='after-target-id-group',
                     fieldOverrides=over))

def reachable(vals, n=6, cap=None):
    s = set()
    for k in range(1, n + 1):
        for c in itertools.combinations_with_replacement(sorted(set(vals)), k):
            t = sum(c)
            if cap is not None: t = min(t, cap)
            s.add(round(t * 2) / 2)
    return sorted(s)

# values per line (display + effect): values; axis lines take their first array
def line_values(L):
    v = L.get('values')
    if not v: return None
    arr = list(v.values())[0]
    return arr

# lines whose values changed previously still lay out their old rows with the values (same count, same ids, unused), so no
# later id moves; the block at the end builds what they use now.
LEGACY_VALUES = {'NF-7040000': [6, 8, 13, 15, 17, 19], 'NF-7006700': [6, 8, 13, 15, 17, 19], 'NF-7040200': [10, 13, 15, 20, 25, 30],
                 'NF-6040100': [12, 18, 24, 28, 32, 36], 'NF-skill-ultimate-damage': [6, 8, 11, 13, 17, 21],
                 'NF-ailment-buildup': [12, 16, 20, 25, 32, 40]}
# the resource / defence lines lay out their rows the same way (the block rewrites them in place)
LEGACY_VALUES.update({'NF-6611001': [8, 10, 12, 14, 16, 18], 'NF-6002600': [6, 8, 10, 12, 14, 16], 'NF-6003000': [75, 90, 110, 130, 150, 175],
                      'NF-7006400': [50, 53, 55, 58, 60, 65], 'NF-6610500': [15, 17, 19, 21, 24, 28], 'NF-6610600': [12, 13, 14, 16, 18, 21],
                      'NF-ultimate-charge-rate': [5, 7, 8, 10, 12, 14], 'NF-6610400': [5, 7, 9, 11, 13, 15],
                      'NF-6610700': [8, 9, 10, 11, 12, 14], 'NF-7000800': [5, 6, 8, 9, 10, 12], 'NF-7001000': [5, 8, 11, 14, 18, 22],
                      'NF-economy': [4, 5, 7, 8, 10, 12]})
# 道具攻击力 VI 40 -> 45; its rows keep the 40 layout, the block adds the new totals
LEGACY_VALUES['NF-6040300'] = [16, 20, 24, 28, 32, 40]
# the total rows keep the 45 layout (allocated, unused); the block at the end
# writes the new values over the per-copy rows
LEGACY_V40B = {'NF-6040300': [16, 20, 24, 28, 32, 45]}
# the total rows (graded.py) and the same-tier rows keep
# the 10/10/16/16/20/20 layout (allocated, unused); the block at the end puts one row set per copy at the band end
for _fid in ('NF-6260000', 'NF-6260300', 'NF-6260400'): LEGACY_VALUES[_fid] = [10, 10, 16, 16, 20, 20]
# 〈武器大类〉 6..19; its sum blocks (laid out by reachable totals) keep the 5..15 layout, the block
# at the end writes the new values over the copy rows (first values x 6 rows of each block, same ids)
LEGACY_VALUES['NF-7330000'] = [5, 8, 10, 12, 13, 15]
LEGACY_VALUES['NF-8340000'] = [5, 8, 10, 12, 13, 15]
axis_vals = defaultdict(set)
for L in LINES:
    s = SPEC[L['id']]
    vals = LEGACY_VALUES.get(L['id']) or line_values(L)
    if isinstance(s, dict) and s['type'] == 'axis': axis_vals[s['axis']] |= {x for x in vals if x is not None}
    if s in ('CLASS', 'CLASS3'):
        for c in ATK_CLASSES:
            for t in c['wep']:
                axis_vals[(f'atk_class_{t}' if s == 'CLASS' else f'c3_{t}')] |= set(vals)
    if s == 'SH3':
        for t in SHIELD_TYPES: axis_vals[f'sh3_{t}'] |= set(vals)
    if s == 'CA3':
        for t in CATALYST_TYPES: axis_vals[f'ca3_{t}'] |= set(vals)

AXIS_ROWS = {}
for key, ax in AXES.items():
    if key in SUM_LAST or key in V61_AXES: continue
    vals = sorted(axis_vals.get(key, ()))
    if not vals: continue
    tmpl = ax['template']
    if ax['kind'] == 'sum':
        # 三件 is a 特色 (best copy only, Core): its own values are enough
        totals = sorted({min(v, ax['cap']) if ax['cap'] else v for v in vals}) if key.startswith('c3_') else reachable(vals, cap=ax['cap'])
        base = alloc(len(totals))
        for i, t in enumerate(totals):
            over = dict(ax['clear']); over.update(ax['fn'](t))
            clone(tmpl, base + i, f'[Relic] {ax["label"]} +{t:g}', over)
        AXIS_ROWS[key] = dict(kind='sum', totals=totals, base=base)
    else:
        vals6 = vals
        base = alloc(len(vals6) * 6)
        for i, v in enumerate(vals6):
            for k in range(6):
                over = dict(ax['clear']); over.update(ax['fn'](v))
                clone(tmpl, base + i * 6 + k, f'[Relic] {ax["label"]} {v:g} #{k + 1}', over)
        AXIS_ROWS[key] = dict(kind='copy', values=vals6, base=base)

# ---------------------------------------------------------------- condition copies: clone the chain, rates ^k
REF = re.compile(r'(SpEffect|spEffect|Occurrence|replace|applyId)')
def closure(roots):
    seen = set(); todo = list(roots)
    while todo:
        i = todo.pop()
        if i in seen or i not in SP or i < 100000: continue
        seen.add(i)
        for k, x in fields(i).items():
            if isinstance(x, int) and x > 0 and REF.search(k) and 'Text' not in k and 'vfx' not in k.lower() and 'icon' not in k.lower() and x in SP:
                todo.append(x)
        for d in (1, 2):
            j = i + d
            if j in SP and j not in seen and rowname(j)[:14] == rowname(i)[:14] and rowname(i): todo.append(j)
    return sorted(seen)
COND = {}
def cond_clones(fid, roots, retarget=None, rates=None):
    cl = closure(roots)
    has_rate = [i for i in cl if any(fields(i).get(f, 1) > 1.0001 for f in ATK)]
    info = dict(roots=roots, closure=cl, rateRows=has_rate, clones={})
    if not has_rate:
        COND[fid] = info; return info
    lo = min(cl); span = max(cl) - lo + 1
    for k in range(2, 7):
        if span <= 64:
            base = alloc(span)
            m = {i: base + (i - lo) for i in cl}
        else:   # far apart: one id each, implicit +1 links would break, so keep them adjacent per cluster
            m = {}
            cl_sorted = sorted(cl); grp = [[cl_sorted[0]]]
            for i in cl_sorted[1:]:
                if i - grp[-1][-1] <= 4: grp[-1].append(i)
                else: grp.append([i])
            for g in grp:
                b = alloc(g[-1] - g[0] + 1)
                for i in g: m[i] = b + (i - g[0])
        for i in cl:
            f = fields(i); over = {}
            for kk, x in f.items():
                if isinstance(x, int) and x in m and REF.search(kk) and 'Text' not in kk: over[kk] = m[x]
            for a in ATK:
                if f.get(a, 1) > 1.0001: over[a] = round(f[a] ** k, 6)
            clone(i, m[i], f'[Relic] {rowname(i)[:40]} x{k}', over)
        info['clones'][k] = [m[r] for r in roots]
        info.setdefault('made', []).extend(m.values())
    COND[fid] = info
    return info

# ---------------------------------------------------------------- build lines
cat_lines = []
for L in LINES:
    fid = L['id']; s = SPEC[fid]
    if fid == 'NF-8340000':   # now the atk_shoot axis; its old C(8340000) copies stay (unused) so no later id moves
        cond_clones('_v31j-8340000', [8340000]); COND.pop('_v31j-8340000')
    vals = line_values(L)
    entry = OrderedDict(id=fid, name=L['name'], colour=COLOUR[L['colour']], slot=0 if L['slot'] == 'function' else 1,
                        budget={'无': 0, '常驻攻击': 1, '条件攻击': 2}[L['budget']], grades=[1, 2, 3, 4, 5, 6] if fid in GRADES_FROM_I else L['grades'], values=vals,
                        allValues=L.get('values'), text=L.get('text', L['name']))
    if s == 'VARIANTS':
        base = {'NF-8630200': [8630200 + 100 * i for i in range(7)], 'NF-8690000': [8690000 + 100 * i for i in range(5)]}[fid]
        base = [b for b in base if b in SP]
        vs = []
        for b in base:
            ids = [b] + [x for x in (b + 1,) if x in SP and fid == 'NF-8630200'] + ([7998004] if fid == 'NF-8630200' else [])
            a = ae_of_sp(b)
            vs.append((VNAME.get(a, rowname(b)), ids))
        s = NV(vs)
    if s == 'FIND':
        s = dict(type='native', variants=[(c['label'], {g: sum((FIND[n] for n in c['members'] if n in FIND), []) for g in range(1, 7)}) for c in CLASSES])
    if s == 'CLASS':
        s = dict(type='axis_class', variants=[(c['label'], [f'atk_class_{t}' for t in c['wep']]) for c in ATK_CLASSES])
    if s == 'CLASS3':
        s = dict(type='axis_class', variants=[(c['label'], [f'c3_{t}' for t in c['wep']]) for c in ATK_CLASSES])
    if s == 'SH3':
        s = dict(type='axis_class', variants=[('', [f'sh3_{t}' for t in SHIELD_TYPES])])
    if s == 'CA3':
        s = dict(type='axis_class', variants=[('', [f'ca3_{t}' for t in CATALYST_TYPES])])
    if s == 'SKILLULT':
        # 提升战技攻击力的复制：子类别 122（技艺）/ 123（绝招），II 起 25%
        b = alloc(2)
        clone(7006700, b, '[Relic] 技艺伤害', dict(magicSubCategoryChange1=122, magicSubCategoryChange2=0, **{a: 1.25 for a in ATK}))
        clone(7006700, b + 1, '[Relic] 绝招伤害', dict(magicSubCategoryChange1=123, magicSubCategoryChange2=0, **{a: 1.25 for a in ATK}))
        cl = {}
        for k in range(2, 7):
            kb = alloc(2)
            clone(7006700, kb, f'[Relic] 技艺伤害 x{k}', dict(magicSubCategoryChange1=122, magicSubCategoryChange2=0, **{a: round(1.25 ** k, 6) for a in ATK}))
            clone(7006700, kb + 1, f'[Relic] 绝招伤害 x{k}', dict(magicSubCategoryChange1=123, magicSubCategoryChange2=0, **{a: round(1.25 ** k, 6) for a in ATK}))
            cl[k] = [kb, kb + 1]
        COND[fid] = dict(roots=[b, b + 1], closure=[b, b + 1], rateRows=[b, b + 1], clones=cl)
        s = dict(type='cond_done', roots=[b, b + 1])
    if s['type'] == 'native':
        vs = s['variants']
        lab = []
        for name, by in vs:
            if name is None:
                sp0 = by[1][0]; a = ae_of_sp(sp0); name = VNAME.get(a, rowname(sp0))
            lab.append(dict(label=name, sp={g: by[g] for g in range(1, 7)}))
        entry['effect'] = dict(type='native', variants=lab)
    elif s['type'] == 'cond_done':
        info = COND[fid]
        entry['effect'] = dict(type='cond', roots=info['roots'], clones=info['clones'], stacks=True)
    elif s['type'] == 'cond':
        info = cond_clones(fid, s['roots'])
        entry['effect'] = dict(type='cond', roots=s['roots'], clones=info['clones'], stacks=bool(info['clones']))
    elif s['type'] == 'axis':
        entry['effect'] = dict(type='axis', axis=s['axis'])
    elif s['type'] == 'axis_class':
        entry['effect'] = dict(type='axis_class', variants=[dict(label=a, axes=b) for a, b in s['variants']])
    elif s['type'] == 'core':
        entry['effect'] = {k: v for k, v in s.items()}
    else:
        entry['effect'] = s
    entry['impl'] = entry['effect']['type'] != 'none'
    # hero-exclusive relics and lines carried over from the in-run ability cards stay legal and keep working on
    # relics already owned, but are no longer rolled (impl 2 in the headers)
    if entry['impl'] and entry['id'] in POOL_OFF: entry['pool'] = False
    # slot moves, colourless numbers, every pool line from 品阶 I (low grades take the first value)
    entry['slots'] = 3 if fid in TO_FUNC else 1 << entry['slot']
    if fid in TO_FUNC: entry['slot'] = 0
    if entry['slot'] == 0 and entry['budget'] == 0 and entry['impl'] and entry.get('pool') is not False and fid not in PAIR_OFF:
        entry['slots'] = 3   # may also roll as the partner of an attack number
    if fid in TO_FUNC_V51: entry['slots'] = 3
    if entry['slot'] == 1: entry['colour'] = NUM_COLOUR
    if entry['impl'] and entry.get('pool') is not False and entry['grades'] != [1, 2, 3, 4, 5, 6]:
        entry['grades'] = [1, 2, 3, 4, 5, 6]
        def fill(a):
            if not a: return a
            first = next((x for x in a if x is not None), None)
            return [first if x is None else x for x in a]
        entry['values'] = fill(entry['values'])
        if entry['allValues']: entry['allValues'] = {k: fill(v) for k, v in entry['allValues'].items()}
    if fid == 'NF-auto-revive' and entry['allValues']:   # the revive is the game's own (赐福余光) at every grade
        entry['allValues'] = {k: v for k, v in entry['allValues'].items() if '血量' not in k}
    cat_lines.append(entry)

# Rows for the mechanisms added on (HKS copies, triggers with a cooldown, ...): allocated after everything
# above so the earlier ids stay where they are.
exec(open(HERE / 'extras.py', encoding='utf-8').read())

# the summed rows for SUM_LATE, allocated after everything so no earlier id moves (their per-copy rows stay unused)
for key in SUM_LATE:
    ax = AXES[key]; vals = sorted(axis_vals[key]); totals = reachable(vals, cap=ax['cap']); base = alloc(len(totals))
    for i, t in enumerate(totals):
        over = dict(ax['clear']); over.update(ax['fn'](t))
        clone(ax['template'], base + i, f'[Relic] {ax["label"]} +{t:g}', over)
    AXIS_ROWS[key] = dict(kind='sum', totals=totals, base=base)
    ax['kind'] = 'sum'

# 双手共持／各持 失衡 +10 / +15 / +20 %. +15 = the native pair 8300101 / 8310101; +10 and +20 are
# copies of the native pair (those rows are shared with weapons: never edited), allocated last so no earlier id moves
stagger = alloc(4)
for k, (src, rate) in enumerate([(8300100, 1.10), (8310100, 1.10), (8300102, 1.20), (8310102, 1.20)]):
    clone(src, stagger + k, f'[Relic] 失衡 +{round(rate * 100 - 100)}% {"共持" if k % 2 == 0 else "各持"}', dict(saAttackPowerRate=rate))
for e in cat_lines:
    if e['id'] == 'NF-7006000':
        e['effect']['variants'][0]['sp'] = {g: [stagger, stagger + 1] if g <= 2 else [8300101, 8310101] if g <= 4 else [stagger + 2, stagger + 3]
                                            for g in range(1, 7)}

# 道具攻击力 showed the previous +20..50 % but put on the fixed native rows at every grade (7040300 +15 %, 89976100 +6 %,
# 89976102 +10 %), and the grease half was not on at all. AtkParam subCategory filters (checked on reg t4): 240 = the mod's tag on
# every thrown item (投掷壶、投掷匕首／库克力／扇形飞刀、飞刀、辉石／重力石、调香、ERR 消耗品), 241 = 召咒魂铃, 242 = 凶兆婴儿／祖灵婴儿头.
# Not 120 / 108 (throwing knife / pot): those also tag Executor Mind skill hits and frost/poison mist effects, and every thrown item
# that has them also has 240 except ER-only ones (Bone Dart, roped / Redmane / Giantsflame pots ...). Now one copy of each per
# value; grease = the native relic markers (stateInfo 2012 / 2386 / 2387: the grease use puts on 7030901 / 7030911 / 7030921
# when the marker is there, 30 s +10 / +17 / +20 % physical). The trigger ids are fixed, so the previous 10..25 % grease steps are
# not reachable: I-II +10, III-IV +17, V-VI +20. Allocated last so no earlier id moves.
ITEM_SRC = ((7040300, '投掷道具'), (89976100, '召咒魂铃'), (89976102, '凶兆婴儿'))
GREASE = {1: 7030900, 2: 7030900, 3: 7030910, 4: 7030910, 5: 7030920, 6: 7030920}
for e in cat_lines:
    if e['id'] != 'NF-6040300': continue
    by_v = {}; _lay = LEGACY_VALUES.get(e['id']) or e['values']   # the old layout
    for v in sorted(set(_lay)):
        b = alloc(len(ITEM_SRC)); by_v[v] = [b + k for k in range(len(ITEM_SRC))]
        for k, (src, label) in enumerate(ITEM_SRC):
            clone(src, b + k, f'[Relic] 道具攻击力 +{v:g}% {label}', {a: round(1 + v / 100, 6) for a in ATK})
    e['effect']['variants'][0]['sp'] = {g: by_v[_lay[g - 1]] + [GREASE[g]] for g in range(1, 7)}
    e['allValues']['涂抹油脂后物理攻击力 %'] = [10, 10, 17, 17, 20, 20]


# by the Undertaker's ult TAE (a909 690000 / 690010 / 695000 / 695010, Type302), so HKS does it (RelicUltFired: the ult request
# of any hero, then the gauge spent within 8 s): marker k (k relics) -> payload k (1.18^k, 40 s). The payloads need no stateInfo
# and Core no longer puts 7036800 (stateInfo 2063) on, so the Undertaker's own event (7036801 needs 2063) stays off: no double.
# The C(7036800) clones above stay allocated (unused) so no id moves.
for e in cat_lines:
    if e['id'] != 'NF-ultimate-attack': continue
    e['effect'] = dict(type='core', mech='hks370')
    hks_rows('NF-ultimate-attack', '发动绝招时攻击力', 7036801,
             lambda k: dict(invocationConditionsStateChange1=0, **{a: round(1.18 ** k, 6) for a in ATK}))

# 发动绝招后能再次使用技艺 for every hero, one charge. The native
# way is TAE event 1020 [2059] in the Undertaker's (and our Malenia's) ult: with a stateInfo 2059 row on, the exe sets the skill

# full refill stays off), HKS RelicUltFired puts the sentinel on (1 s, not synced), and Core gives the local player one charge
# when the sentinel shows up (CSChrSkillModule = [[chr+0x1B8]+0x148]: +0x20 charges, +0x21 cap, +0x24 elapsed cooldown).
SKILL_SENTINEL = 0
for e in cat_lines:
    if e['id'] != 'NF-ultimate-skill-reset': continue
    mark, SKILL_SENTINEL = HKS_FIXED['NF-ultimate-skill-reset'][0]
    clone(9778500, mark, '[Relic] HKS marker 发动绝招后技艺 +1 次', {'isDisableNetSync': 0})
    clone(9778500, SKILL_SENTINEL, '[Relic] 发动绝招后技艺 +1 次 sentinel (Core)', {'effectEndurance': 1.0, 'isDisableNetSync': 1})
    e['effect']['variants'][0]['sp'] = {g: [mark] for g in range(1, 7)}
    HKS['NF-ultimate-skill-reset'] = dict(markers=[mark], sentinel=SKILL_SENTINEL)
(OUT / 'hks_ids.json').write_text(json.dumps(HKS, ensure_ascii=False, indent=1), encoding='utf-8')



# native payload, so several ailments at once only refresh it. 骤死 has no native vicinity signal. Allocated last.
VICINITY = ((379, '出血'), (2280, '冻伤'), (380, '中毒／腐败'), (2378, '睡眠'), (2379, '发狂'))
for e in cat_lines:
    if e['id'] != 'NF-7260900': continue
    b = alloc(len(VICINITY))
    for k, (si, label) in enumerate(VICINITY):
        clone(7260900, b + k, f'[Relic] 周围{label}时持续恢复血量', {'invocationConditionsStateChange1': si})
    e['effect']['variants'][0]['sp'] = {g: [7260900] + [b + k for k in range(len(VICINITY))] for g in range(1, 7)}


# own 振奋香药 bubble 503500 (damage taken x0.1, its icon and look) made permanent, gone when damaged (deleteCriteriaDamage 12, stateInfo
# 0, as 深渊) and handing over to layer k-1 (replaceSpEffectId), so putting on layer n blocks n hits with no Core in between. Only the
# bubble, not the aromatic's +10 % attack. Core puts the top layer on at the start and again at a grace: the marker row has no effect and
# goes away at a grace (eraseOnBonfireRecover), and NR levels up only at a grace, so either one = refill. None synced (Core puts them on
# locally; a synced copy would never lose its layers on a teammate's screen).
BUBBLE_LAYERS = []
BUBBLE_MARK = 0
BUBBLE_CHARGES = [0, 1, 1, 1, 1, 1, 1]
# the aromatic's look 5306 is playCategory 3 / priority 21;
# Finale's concealment look 503500 is category 3 / priority 11 and wins the category, so the bubble look went and came back (the row
# stayed on). The always-on bubble also held back every category-3 buff look above 21. Own look row, category 0 (as CURSE_HOWL_VFX).

BUBBLE_VFX = 89795416   # SpEffectVfx (its own table; the number of bubble layer 1)
for e in cat_lines:
    if e['id'] != 'NF-bubble-shield': continue
    b = alloc(4); BUBBLE_LAYERS = [b, b + 1, b + 2]; BUBBLE_MARK = b + 3
    raw_clone('SpEffectVfxParam', 5306, BUBBLE_VFX, '[Relic] 泡泡盾 特效（独立类别）', {'midstSfxId': 4750},
              {'playCategory': 0, 'playPriority': 0})
    for k in range(3):
        clone(503500, b + k, f'[Relic] 泡泡盾 第 {k + 1} 层（振奋香药 503500，受到伤害换成下一层）',
              dict(effectEndurance=-1.0, stateInfo=0, deleteCriteriaDamage=12, replaceSpEffectId=b + k - 1 if k else -1,
                   isDisableNetSync=1, vfxId=BUBBLE_VFX))
    clone(9778500, BUBBLE_MARK, '[Relic] 泡泡盾 赐福标记（赐福恢复时消失）',
          dict(effectEndurance=-1.0, eraseOnBonfireRecover=1, isDisableNetSync=1))
    e['effect'] = dict(type='core', mech='bubble', which=0)
    e['values'] = BUBBLE_CHARGES[1:]

# 使用魔法或祷告将辅助效果附加在自己身上时. The vanilla
# buff prayers fire 7037001 from Magic slot 10 (and put it in a slot the cast already fires for 7900 / 7476 / 7461). The rest
# never fire an empty slot (the vanilla buff sorceries' a411 / a412 fire RefType 0 only; 7441 / 7444 fire slot 1 only, 7445 has no
# free slot), so Core puts 7037001 on when one of their own buff rows shows up on the player while a root of this line is on.
# Recluse cocktails (8002 / 8003 / 8015) are a hero skill, not a spell: left out.
SELF_BUFF_ROWS = (
    (1446000, 4460, '学者武装'), (1447000, 4470, '学者护盾'), (1449000, 4490, '冰霜武装'),
    (99016013, 7441, '移植 7441 Pledged Blade'), (99016020, 7444, '移植 7444 Blessed Aeonia'),
    (99016023, 7445, '移植 7445 Frenzyflame Armament'), (14000026, 12010005, '移植 12010005（ERR 4850，武器附魔 120 秒）'))
SELF_BUFF_ROOTS = []
for e in cat_lines:
    if e['id'] == 'NF-self-prayer-attack':
        SELF_BUFF_ROOTS = list(e['effect']['roots']) + [c for k in range(2, 7) for c in e['effect']['clones'].get(k, [])]

# a native one-shot listener on state 625 (the flask heal row
# 501000 carries it when the drink lands; 深渊 hangs its after-drink curses there) puts a 1 s marker on and re-arms after 0.5 s
# (the 6851700 / 6851702 pair, as 深渊). Core sees the marker and puts on one of six at random; different kinds
# stay side by side, the same kind again is re-put (fresh 30 s).
# Grade = the highest equipped. Rows: [grade 1..6][kind 0..5]; kind 1 (专注) is instant.
FLASK_KINDS = ('攻击力', '恢复专注', '持续回血', '减伤率', '持续恢复专注', '强韧度')
FLASK_VALS = {   # per grade I..VI
    '攻击力 %': [8, 10, 12, 14, 16, 20],
    '恢复专注 %': [15, 18, 21, 25, 30, 35],
    '每 2 秒回血 %': [0.6, 0.8, 1.0, 1.2, 1.4, 1.6],
    '减伤 %': [10, 12, 15, 18, 21, 25],
    '每 2 秒恢复专注 %': [1.2, 1.4, 1.6, 2.0, 2.4, 2.8],
    '受到的削韧 -%': [20, 25, 30, 35, 40, 50]}
FLASK_SECONDS = 30.0
FLASK_TRIGGER = FLASK_REARM = FLASK_MARK = FLASK_BASE = 0
# grade g (0-based), kind k -> cloneargs; ally=True is
# the copy 圣杯瓶援护's bullet puts on nearby allies (allies only, synced like the game's 7010241). The two kinds copied from
# conditional relic rows drop their condition (7035502 waited for madness 2279, 7030002 for a totem stela 2008).
ALLY_TARGET = dict(effectTargetSelfTarget=0, effectTargetFriendlyTarget=1, effectTargetEnemy=0, effectTargetOpposeTarget=0,
                   effectTargetAttacker=0, isDisableNetSync=0)
def flask_row(g, k, dst, ally=False):
    V = list(FLASK_VALS.values()); d = FLASK_SECONDS; v = V[k][g]
    tag = f'圣杯瓶{"援护 我方" if ally else ""}随机增益 {"I II III IV V VI".split()[g]}'
    src, label, over = [
        (503501, f'攻击力 +{v}%', dict({a: round(1 + v / 100, 6) for a in ATK}, effectEndurance=d, vfxId=-1)),
        (3506, f'恢复专注 {v}%', dict(changeMpRate=-float(v))),
        (7260901, f'持续回血 每 2 秒 {v}%', dict(effectEndurance=d, motionInterval=2.0, changeHpRate=-v, changeHpPoint=0)),
        (7037101, f'减伤 {v}%', dict(
            {f: round(1 - v / 100, 6) for f in PHYS_CUT + ELEM_CUT},
            **{f: 1.0 for f in ('poisonDefDamageRate', 'diseaseDefDamageRate', 'bloodDefDamageRate', 'curseDefDamageRate',
                                'freezeDefDamageRate', 'sleepDefDamageRate', 'madnessDefDamageRate')},
            toughnessDamageCutRate=1.0, effectEndurance=d, motionInterval=d + 1, vfxId=-1, spEffectTextId_1=121134,
            spEffectTextId_2=-1, secondaryIconId=-1)),
        (7035502, f'持续恢复专注 每 2 秒 {v}%', dict(effectEndurance=d, motionInterval=2.0, changeMpRate=-v, changeMpPoint=0,
                                                invocationConditionsStateChange1=0)),
        (7030002, f'受到的削韧 -{v}%', dict(toughnessDamageCutRate=round(1 - v / 100, 6), effectEndurance=d, motionInterval=d + 1,
                                        invocationConditionsStateChange1=0)),
    ][k]
    return src, dst, f'[Relic] {tag} {label}', dict(over, **(ALLY_TARGET if ally else dict(isDisableNetSync=1)))
for e in cat_lines:
    if e['id'] != 'NF-flask-random-buff': continue
    t = alloc(3)
    FLASK_TRIGGER, FLASK_REARM, FLASK_MARK = t, t + 1, t + 2
    clone(6851700, FLASK_TRIGGER, '[Relic] 圣杯瓶随机增益 触发（状态 625 喝完）',
          dict(invocationConditionsStateChange1=625, cycleOccurrenceSpEffectId=FLASK_MARK, replaceSpEffectId=FLASK_REARM, isDisableNetSync=1))
    clone(6851702, FLASK_REARM, '[Relic] 圣杯瓶随机增益 重挂', dict(effectEndurance=0.5, replaceSpEffectId=FLASK_TRIGGER, isDisableNetSync=1))
    clone(9778500, FLASK_MARK, '[Relic] 圣杯瓶随机增益 标记（Core 抽）', dict(effectEndurance=1.0, isDisableNetSync=1))
    FLASK_BASE = alloc(36)
    for g in range(6):
        for k in range(6): clone(*flask_row(g, k, FLASK_BASE + g * 6 + k))
    e['effect'] = dict(type='core', mech='flaskbuff', which=0)
    e['allValues'] = dict(FLASK_VALS)
    e['values'] = FLASK_VALS['攻击力 %']

# 商店 轮盘券 (goods SHOP_COUPON_GOODS, build_reg) puts this marker on when used; Core opens one free spin.
exec(open(HERE / 'shop_ids.py', encoding='utf-8').read())
SHOP_COUPON_MARK = alloc(1)
clone(9778500, SHOP_COUPON_MARK, '[Relic] 轮盘券 使用标记（Core 开一次免费轮盘）', dict(effectEndurance=1.0, isDisableNetSync=1))

# grade-scaled values for the lines that did not move with grade (graded.py)
exec(open(HERE / 'graded.py', encoding='utf-8').read())


# teammate's HP drop to zero and sets row n to the total for n active stacks.

# RelicBuffs.inc times each stack for 30 s and swaps the active row. Count each teammate (Steam id) once until
# the player uses a grace (the 泡泡盾 grace mark / a level up). Local only. Allocated after graded.py so no earlier id moves.
ALLY_STACKS = 5   # up to 5 teammates (6-player rooms)
ALLY_ROWS = []
for e in cat_lines:
    if e['id'] != 'NF-ally-down-buff': continue
    b = alloc(ALLY_STACKS); ALLY_ROWS = list(range(b, b + ALLY_STACKS))
    av = e['allValues']; atk, cut, sec = av['攻击力 %'][0], av['减伤 %'][0], float(av['持续 秒'][0])
    for k, r in enumerate(ALLY_ROWS):   # 7037101 = 蓄力魔法减伤 (spCategory 20: the same id refreshes in place, icon 20408)
        n = k + 1
        clone(7037101, r, f'[Relic] 我方濒死 {n} 层（攻击力 +{atk * n:g}%、减伤 x{(1 - cut / 100) ** n:.4g}、{sec:g} 秒）', dict(
            {a: round(1 + atk * n / 100, 6) for a in ATK}, **{f: round((1 - cut / 100) ** n, 6) for f in PHYS_CUT + ELEM_CUT},
            **{f: 1.0 for f in ('poisonDefDamageRate', 'diseaseDefDamageRate', 'bloodDefDamageRate', 'curseDefDamageRate',
                                'freezeDefDamageRate', 'sleepDefDamageRate', 'madnessDefDamageRate')},
            toughnessDamageCutRate=1.0, effectEndurance=sec, motionInterval=sec + 1, vfxId=-1,
            spEffectTextId_1=ALLY_ROWS[0], spEffectTextId_2=-1, secondaryIconId=-1, isDisableNetSync=1))
    e['effect'] = dict(type='core', mech='allydown', rows=ALLY_ROWS)

# SUM_LAST axes after everything else (same rows as the main loop's 'sum' branch)
for key in SUM_LAST:
    ax = AXES[key]; vals = sorted(axis_vals[key])
    if ax['kind'] == 'copy':   # sh3_90: same rows as the main loop's 'copy' branch
        base = alloc(len(vals) * 6)
        for i, v in enumerate(vals):
            for k in range(6):
                over = dict(ax['clear']); over.update(ax['fn'](v))
                clone(ax['template'], base + i * 6 + k, f'[Relic] {ax["label"]} {v:g} #{k + 1}', over)
        AXIS_ROWS[key] = dict(kind='copy', values=vals, base=base)
        continue
    totals = sorted({min(v, ax['cap']) if ax['cap'] else v for v in vals}) if key.startswith('c3_') else reachable(vals, cap=ax['cap'])
    base = alloc(len(totals))
    for i, t in enumerate(totals):
        over = dict(ax['clear']); over.update(ax['fn'](t))
        clone(ax['template'], base + i, f'[Relic] {ax["label"]} +{t:g}', over)
    AXIS_ROWS[key] = dict(kind='sum', totals=totals, base=base)
# 血量偏低时，提升攻击力 — 有条件攻击、同词条多件相加（同 graded.py 的 V20_COND：每个可达合计一行，Core 挂最大的 <= 合计）。
# 不进 V20_COND：那会把它的旧 C(8660000) 复制行放进 holes，改掉后面各行的号；旧复制行照旧留着不用，新行排在号段最后。
_e = LINE['NF-8660000']; _vals = _e['values']; assert _vals and len(_vals) == 6 and None not in _vals and _e['slot'] == 1
_tot = reachable(_vals); _bt = []
for t in _tot:
    b = alloc(1)
    clone(8660000, b, f'[Relic] 低血攻击力 +{t:g}', {a: round(1 + t / 100, 6) for a in ATK})
    _bt.append([b])
_e['effect'] = dict(type='cond', roots=[8660000], clones={}, stacks=True, totals=_tot, byTotal=_bt)
V20_ROWS['NF-8660000'] = len(_tot)
# 道具攻击力 and 卢恩／商店 were native lines, and Core counts only the best copy of a
# native line. Now 同条多件相加 like the other 有条件 attack lines: one row set per reachable total, Core puts on the largest <= the
# sum. New rows at the band end; the old per-value rows stay allocated, unused. 道具攻击力's grease half is the game's three fixed
# markers (+10 / +17 / +20 %), which can't add: the tier of the total (the grade whose value the total reaches), so one copy is as before.
_e = LINE['NF-6040300']; _vals = LEGACY_VALUES.get('NF-6040300') or _e['values']; assert _vals and len(_vals) == 6 and None not in _vals and _e['slot'] == 1
_tot = reachable(_vals); _bt = []
for t in _tot:
    b = alloc(len(ITEM_SRC))
    for k, (src, label) in enumerate(ITEM_SRC):
        clone(src, b + k, f'[Relic] 道具攻击力 合计 +{t:g}% {label}', {a: round(1 + t / 100, 6) for a in ATK})
    _bt.append([b + k for k in range(len(ITEM_SRC))] + [GREASE[max(g for g in range(1, 7) if _vals[g - 1] <= t)]])
_e['effect'] = dict(type='cond', roots=[s for s, _ in ITEM_SRC] + [GREASE[1]], clones={}, stacks=True, totals=_tot, byTotal=_bt)
V20_ROWS['NF-6040300'] = len(_tot) * len(ITEM_SRC)
_e = LINE['NF-economy']; _vals = LEGACY_VALUES.get('NF-economy') or _e['values']   # layout, rewritten below
assert _vals and len(_vals) == 6 and None not in _vals and _e['slot'] == 1
_tot = reachable(_vals); _bt = []
for t in _tot:
    b = alloc(1)
    clone(7110000, b, f'[Relic] 获得的卢恩 合计 +{t:g}%', {'soulRate': round(1 + t / 100, 6)})
    _bt.append([b, 7230000])
_e['effect'] = dict(type='cond', roots=[7110000, 7230000], clones={}, stacks=True, totals=_tot, byTotal=_bt)
V20_ROWS['NF-economy'] = len(_tot)
# attack lines put one row set on per copy
# and the game multiplies them (spCategory 10 rows each take effect). 卢恩、异常累积、血量／专注／精力／圣杯瓶／有效时间／绝招量表／
# 黑夜雨 stay added. 对异常 as the game: the same tier counts once, different tiers multiply.
#   常驻 axes (物理／属性／魔法与祷告／射击／〈武器大类〉): rows rewritten in place - the first values x 6 rows of each old sum block
#   become the copy rows (Core AxCopy: base + value index * 6 + copy), the rest of the block stays as it was, unused.
#   异常累积: new values (sum), rewritten in place from the block start (fewer totals than before).
#   有条件 attack lines: Cond.stacks 2, one row set per (value, copy) at the band end; the old total rows stay, unused.
#   道具攻击力's grease half: each copy its own tier marker, so as the game the same tier counts once, different tiers multiply.
_pos = {o['targetRowId']: n for n, o in enumerate(rows) if o['targetParam'] == 'SpEffectParam'}
def reclone(src, dst, name, over):
    n = _pos[dst]; clone(src, dst, name, over); rows[n] = rows.pop()
V35_ROWS = {}
for key in [k for k in AXIS_ROWS if k in ('atk_phys', 'atk_elem', 'atk_spell', 'atk_shoot') or k.startswith('atk_class_')]:
    r = AXIS_ROWS[key]; ax = AXES[key]; assert r['kind'] == 'sum', key
    vals = sorted(axis_vals[key]); assert len(vals) * 6 <= len(r['totals']), key
    for i, v in enumerate(vals):
        for k in range(6):
            over = dict(ax['clear']); over.update(ax['fn'](v))
            reclone(ax['template'], r['base'] + i * 6 + k, f'[Relic] {ax["label"]} {v:g} #{k + 1}', over)
    AXIS_ROWS[key] = dict(kind='copy', values=vals, base=r['base']); ax['kind'] = 'copy'
    V35_ROWS[key] = len(vals) * 6
_r = AXIS_ROWS['atk_ailment']; _ax = AXES['atk_ailment']; _vals = LINE['NF-ailment-buildup']['values']
_tot = reachable(_vals, cap=_ax['cap']); assert len(_tot) <= len(_r['totals'])
for i, t in enumerate(_tot):
    over = dict(_ax['clear']); over.update(_ax['fn'](t))
    reclone(_ax['template'], _r['base'] + i, f'[Relic] {_ax["label"]} +{t:g}', over)
AXIS_ROWS['atk_ailment'] = dict(kind='sum', totals=_tot, base=_r['base']); axis_vals['atk_ailment'] = set(_vals)
V35_ROWS['atk_ailment'] = len(_tot)
def per_copy(fid, roots, make, tier=False):
    e = LINE[fid]; vals = e['values']; assert vals and len(vals) == 6 and None not in vals and e['slot'] == 1, fid
    dv = sorted(set(vals)); ids = []
    for v in dv:
        if tier: one = make(v, None, vals.index(v) + 1); ids.append([one] * 6)   # the same tier = the same rows: counted once
        else: ids.append([make(v, j, vals.index(v) + 1) for j in range(6)])
    e['effect'] = dict(type='cond', roots=roots, clones={}, stacks=True, perCopy=dict(values=dv, ids=ids, tier=tier))
    V35_ROWS[fid] = len({x for row in ids for c in row for x in c if BASE <= x < BASE + 10000})
def chain_make(fid):
    chain, roots, base_v = V20_COND[fid]
    def make(v, j, g):
        tag = f'+{v:g}%' + (f' #{j + 1}' if j is not None else ' 档')
        m = clone_chain(chain, tag, lambda i, f, v=v, b=base_v: {a: round(1 + (f[a] - 1) * v / b, 6) for a in ATK if f.get(a, 1) > 1.0001})
        return [m[x] for x in roots]
    return roots, make
for _fid in ('NF-7006600', 'NF-6040100', 'NF-7040000', 'NF-7040200', 'NF-7006700'):
    per_copy(_fid, *chain_make(_fid))
for _fid in ('NF-6260000', 'NF-6260300', 'NF-6260400'):
    _v45 = LINE[_fid]['values']; LINE[_fid]['values'] = LEGACY_VALUES[_fid]   # the tier layout (allocated, unused)
    per_copy(_fid, *chain_make(_fid), tier=True)
    LINE[_fid]['values'] = _v45
def _low(v, j, g):
    b = alloc(1); clone(8660000, b, f'[Relic] 低血攻击力 +{v:g}% #{j + 1}', {a: round(1 + v / 100, 6) for a in ATK}); return [b]
per_copy('NF-8660000', [8660000], _low)
def _skult(v, j, g):
    b = alloc(2); r = {a: round(1 + v / 100, 6) for a in ATK}
    clone(7006700, b, f'[Relic] 技艺伤害 +{v:g}% #{j + 1}', dict(magicSubCategoryChange1=122, magicSubCategoryChange2=0, **r))
    clone(7006700, b + 1, f'[Relic] 绝招伤害 +{v:g}% #{j + 1}', dict(magicSubCategoryChange1=123, magicSubCategoryChange2=0, **r))
    return [b, b + 1]
per_copy(SKILLULT_ID, [7006700, 7006700], _skult)
def _item(v, j, g):
    b = alloc(len(ITEM_SRC))
    for k, (src, label) in enumerate(ITEM_SRC):
        clone(src, b + k, f'[Relic] 道具攻击力 +{v:g}% {label} #{j + 1}', {a: round(1 + v / 100, 6) for a in ATK})
    return [b + k for k in range(len(ITEM_SRC))] + [GREASE[g]]
_item_sum = LINE['NF-6040300']['effect']   # the total rows
_item_vals = LINE['NF-6040300']['values']; LINE['NF-6040300']['values'] = LEGACY_VALUES['NF-6040300']   # the layout
per_copy('NF-6040300', [s for s, _ in ITEM_SRC] + [GREASE[1]], _item)
_item_pc = LINE['NF-6040300']['effect']   # these per-copy rows get the new values (block at the end)
LINE['NF-6040300']['values'] = _item_vals
# 道具攻击力 adds again, on the total rows (grease = the tier of the total). The
# per-copy rows above stay allocated, unused, so no id moves.
# VI 40 -> 45. A total the rows already have keeps its row set; the totals only 45 reaches get
# new row sets at the band end. Grease = the tier the total reaches under the new values.
_old = dict(zip(_item_sum['totals'], _item_sum['byTotal'])); _vals = LEGACY_V40B.get('NF-6040300', _item_vals)   # the layout
_tot = reachable(_vals); _bt = []; _new = 0
for t in _tot:
    g = max(gg for gg in range(1, 7) if _vals[gg - 1] <= t)
    if t in _old: ids3 = _old[t][:len(ITEM_SRC)]
    else:
        b = alloc(len(ITEM_SRC)); ids3 = [b + k for k in range(len(ITEM_SRC))]; _new += 1
        for k, (src, label) in enumerate(ITEM_SRC):
            clone(src, b + k, f'[Relic] 道具攻击力 合计 +{t:g}% {label}', {a: round(1 + t / 100, 6) for a in ATK})
    _bt.append(ids3 + [GREASE[g]])
LINE['NF-6040300']['effect'] = dict(_item_sum, totals=_tot, byTotal=_bt)
V35_ROWS['NF-6040300 v40b new totals'] = _new * len(ITEM_SRC)
# new values written
# in place over the rows (LEGACY_VALUES kept every count and id), no new rows. 'copy' axes: the first values x 6 rows of each
# block; 'sum' axes and 卢恩: the first totals of each block, the rest stays as it was, unused. 有效时间: the game's own 7006400
# (+50 %), a native line, so Core puts on the best copy only (its axis rows stay, unused).
V37_ROWS = {}
def _axis_of(key):
    us = [f for f, s in SPEC.items() if isinstance(s, dict) and s.get('type') == 'axis' and s['axis'] == key]
    assert len(us) == 1, (key, us); return us[0]
for key in ('dr_phys', 'dr_elem', 'resist', 'fpcost', 'cooldown', 'poise'):
    r = AXIS_ROWS[key]; ax = AXES[key]; assert r['kind'] == 'copy', key
    vals = sorted(set(LINE[_axis_of(key)]['values'])); assert len(vals) <= len(r['values']), key
    for i, v in enumerate(vals):
        for k in range(6):
            over = dict(ax['clear']); over.update(ax['fn'](v))
            reclone(ax['template'], r['base'] + i * 6 + k, f'[Relic] {ax["label"]} {v:g} #{k + 1}', over)
    AXIS_ROWS[key] = dict(kind='copy', values=vals, base=r['base']); axis_vals[key] = set(vals)
    V37_ROWS[key] = len(vals) * 6
for key in ('hp', 'fp', 'st', 'ult'):
    r = AXIS_ROWS[key]; ax = AXES[key]; assert r['kind'] == 'sum', key
    vals = LINE[_axis_of(key)]['values']; tot = reachable(vals, cap=ax['cap']); assert len(tot) <= len(r['totals']), (key, len(tot), len(r['totals']))
    for i, t in enumerate(tot):
        over = dict(ax['clear']); over.update(ax['fn'](t))
        reclone(ax['template'], r['base'] + i, f'[Relic] {ax["label"]} +{t:g}', over)
    AXIS_ROWS[key] = dict(kind='sum', totals=tot, base=r['base']); axis_vals[key] = set(vals)
    V37_ROWS[key] = len(tot)
_e = LINE['NF-economy']; _ids = [bt[0] for bt in _e['effect']['byTotal']]
_tot = reachable(_e['values']); assert len(_tot) <= len(_ids)
for i, t in enumerate(_tot):
    reclone(7110000, _ids[i], f'[Relic] 获得的卢恩 合计 +{t:g}%', {'soulRate': round(1 + t / 100, 6)})
_e['effect'] = dict(_e['effect'], totals=_tot, byTotal=[[_ids[i], 7230000] for i in range(len(_tot))])
V37_ROWS['NF-economy'] = len(_tot)
_e = LINE['NF-7006400']; assert _e['values'] == [50] * 6 and abs(fields(7006400)['extendLifeRate'] - 1.5) < 1e-6
_e['effect'] = dict(type='native', variants=[dict(label='', sp={g: [7006400] for g in range(1, 7)})])
# 道具攻击力 uses multiplicative stacking (one row set
# per copy, the game multiplies them; grease = each copy its own tier marker). The new values are written in place over the
# per-copy rows (6 values x 6 copies x 3 sources, same count and ids); the total rows stay allocated, unused. No new rows.
_pos.update({o['targetRowId']: n for n, o in enumerate(rows) if o['targetParam'] == 'SpEffectParam' and o['targetRowId'] not in _pos})
_e = LINE['NF-6040300']; _pc = _item_pc['perCopy']; _vals = _e['values']; _dv = sorted(set(_vals))
assert len(_dv) <= len(_pc['values']) and not _pc['tier'] and len(_vals) == 6
_ids = []
for i, v in enumerate(_dv):
    _row = []
    for j in range(6):
        _old = _pc['ids'][i][j]
        for k, (src, label) in enumerate(ITEM_SRC):
            reclone(src, _old[k], f'[Relic] 道具攻击力 +{v:g}% {label} #{j + 1}', {a: round(1 + v / 100, 6) for a in ATK})
        _row.append(_old[:len(ITEM_SRC)] + [GREASE[_vals.index(v) + 1]])
    _ids.append(_row)
_e['effect'] = dict(_item_pc, perCopy=dict(values=_dv, ids=_ids, tier=False))
V37_ROWS['NF-6040300 v41b'] = len(_dv) * 6 * len(ITEM_SRC)
# its 血量上限 x0.80 needs rows under x1.00 (kEngHp starts there); allocated last, nothing above moves
# one contiguous block (Core finds a row as base + value - lo; alloc(1) per row would step over the HKS_FIXED ids up here)
_hp0 = alloc(20)
for _i in range(20): clone(7610400, _hp0 + _i, f'[Relic] 核心遗物 血量上限 x{(80 + _i) / 100:.2f}', {'maxHpRate': round((80 + _i) / 100, 6)})
ENGINE['hp0'] = dict(base=_hp0, lo=80, hi=99)
# 对异常
# like every other attack line: one row set per copy, the game multiplies them (distinct ids; same-id rows with spCategory 0 would
# replace each other, which is what made the same tier count once). Allocated last, nothing above moves.
for _fid in ('NF-6260000', 'NF-6260300', 'NF-6260400'):
    assert LINE[_fid]['values'] == [20] * 6, _fid
    _n35 = V35_ROWS[_fid]; per_copy(_fid, *chain_make(_fid))
    V37_ROWS[f'{_fid} v45'] = V35_ROWS[_fid]; V35_ROWS[_fid] = _n35
# 〈武器大类〉 copy rows rewritten in place with
# 6/8/13/15/17/19; no new rows. 强化防御反击 back to 11..33 needs nothing here (per_copy rows).
_cls = [k for k in AXIS_ROWS if k.startswith('atk_class_')]; _v46 = sorted(set(LINE['NF-7330000']['values']))
assert len(_v46) == 6 and _cls, _v46   # 6/8/12/14/16/18 written over the same rows
for key in _cls:
    r = AXIS_ROWS[key]; ax = AXES[key]; assert r['kind'] == 'copy' and len(_v46) <= len(r['values']), key
    for i, v in enumerate(_v46):
        for k in range(6):
            over = dict(ax['clear']); over.update(ax['fn'](v))
            reclone(ax['template'], r['base'] + i * 6 + k, f'[Relic] {ax["label"]} {v:g} #{k + 1}', over)
    AXIS_ROWS[key] = dict(kind='copy', values=_v46, base=r['base']); axis_vals[key] = set(_v46)
    V37_ROWS[f'{key} v46'] = len(_v46) * 6

# native 7034101 -> 7034102, both needing an active stateInfo 2268 (7034100) and both isWaitModeDelete. The exe (9545e873,
# 0x14050f740 / 0x14050fa02) deletes such a row the frame its condition fails, and still counts it as ended (0x1405113f0), so
# 7034101 hands over to 7034102 and that goes too: on every hero but the Recluse the icon flashes and is gone. As 发动绝招时提升
# 攻击力: HKS RelicUltFired puts an own payload on = 7034102 without the condition. It keeps spCategory 202 / priority 90
# (202 replaces only the same priority, 0x140511450), so on the Recluse it and her own TAE's 7034102 / 7034104 replace each
# other: no double x1.5. Allocated last (an HKS literal: multiple of 8, float32); nothing above moves.
ULT_HP_PAYLOAD = alloc(1, align=8)
assert ULT_HP_PAYLOAD == 89798200, ULT_HP_PAYLOAD
clone(7034102, ULT_HP_PAYLOAD, '[Relic] 发动绝招时血量上限 x1.5', {'invocationConditionsStateChange1': 0})
HKS['NF-ultimate-max-hp'] = dict(markers=[7034100], payloads=[ULT_HP_PAYLOAD])
# as the game's 对陷入中毒的敌人 (7260000: stateInfo 2110, the
# attack rates count while the target has a node whose stateInfo = enemyStateInfoTrigger). The trigger is our own state 32600;
# STRONG_MARK (an empty 9778500 copy carrying it, permanent) goes into a free spEffectID slot of every 强敌 / 夜晚首领 / 群体首领 /
# 夜王 NpcParam row (tree-line reg). Copies multiply like the other attack lines (one row set per copy). Allocated last.
STRONG_STATE = 32600   # enemyStateInfoTrigger is s16: an unused state under 32768
def _strong(v, j, g):
    b = alloc(1); clone(7260000, b, f'[Relic] 对强敌攻击力 +{v:g}% #{j + 1}', dict({a: round(1 + v / 100, 6) for a in ATK}, enemyStateInfoTrigger=STRONG_STATE)); return [b]
per_copy('NF-strong-foe', [7260000], _strong)
LINE['NF-strong-foe']['impl'] = True
STRONG_MARK = alloc(1)
clone(9778500, STRONG_MARK, '[Relic] 强敌标记（对强敌攻击力）', {'stateInfo': STRONG_STATE})
V37_ROWS['NF-strong-foe v51'] = V35_ROWS.pop('NF-strong-foe') + 1
# 自身异常诅咒, five 特色 with no grades or numbers.
# Cost, three rows per ailment: A is kept on by Core (own state 32601 + k; cycles B every second, as 7170100 -> 7170101); B waits
# for damage (condition = A's state, so it goes quiet once A is off; deleteCriteriaDamage as the game's 深夜诅咒 6820000) and is
# replaced by C, 0.1 s, which puts the game's 深夜诅咒 buildup row on once. Only A is Core-kept, so Core's re-add never meets the
# replace chain (6820000 <-> 6820001 swap the kept row itself). All three stay local (isDisableNetSync).
# Payoffs: 严霜 and the rot mist are the game's own conditional rows (invocationConditionsStateChange1 = the ailment's stateInfo,
# as 8690x00); 毒箭 / 鲜血 / 深眠 / 癫火 Core puts on when it sees the state on the local player (RelicCurse.inc).
assert alloc(CURSE_N) == CURSE_BASE, next_id[0]
CURSE_STATE = 32601   # own states (s16 like STRONG_STATE), one per ailment
CURSE_BU = 89797060   # Bullet / BehaviorParam_PC, reserved with the task's ids/ (89797060..89797069)
CURSE_ROT_VFX = 89797060   # Bullet FXR for the small rot mist.
# A also lowers that ailment's resistance by 80 points, the size of
# the game's own lowered-resistance rows (relic 7501100 / 深夜诅咒 6850200: -80 to every ailment; the resistance relics are +75..+130)
CURSE_RESIST = ('changePoisonResistPoint', 'changeDiseaseResistPoint', 'changeFreezeResistPoint', 'changeBloodResistPoint',
                'changeMadnessResistPoint', 'changeSleepResistPoint')   # same order as CURSE_AIL
for _k, (_nm, _pay) in enumerate(CURSE_AIL):
    _a = curse_cost(_k); _st = CURSE_STATE + _k
    clone(7170100, _a, f'[Relic] 诅咒 {_nm} 常驻', {'stateInfo': _st, 'cycleOccurrenceSpEffectId': _a + 1, 'motionInterval': 1.0, 'isDisableNetSync': 1,
                                                  CURSE_RESIST[_k]: -80})
    clone(6820000, _a + 1, f'[Relic] 诅咒 {_nm} 等受伤', {'replaceSpEffectId': _a + 2, 'invocationConditionsStateChange1': _st, 'spCategory': 0,
                                                       'isDisableNetSync': 1})
    clone(6820001, _a + 2, f'[Relic] 诅咒 {_nm} 累积', {'replaceSpEffectId': -1, 'cycleOccurrenceSpEffectId': _pay, 'spCategory': 0, 'isDisableNetSync': 1})
_R = CURSE_ROW
# 腐败眷属: 毒箭 = 铁之眼毒爆's three seeking bolts (99832000 -> 99832001 -> 99832002; sfx 98960017 is already in the player bullet
# table), 15 m, poison 20003 (40, GF-mapped) instead of 20013, no landing mist. Core puts the spawn row on (as IroneyePoisonBurst).
clone(99832001, _R['poison_spawn'], '[Relic] 腐败眷属的诅咒 毒箭', {'behaviorId': CURSE_BU, 'isDisableNetSync': 1})
raw_clone('BehaviorParam_PC', 99832000, CURSE_BU, '[Relic] 腐败眷属的诅咒 毒箭', {'refType': 1, 'refId': 99832000}, {'refId': CURSE_BU})
raw_clone('Bullet', 99832000, CURSE_BU, '[Relic] 腐败眷属的诅咒 毒箭 起点', {'HitBulletID': 99832001}, {'HitBulletID': CURSE_BU + 1})
# the native bolts home on the owner's lock-on target, so unlocked they
# flew straight. The three now find their own target the way Glintblade Phalanx / 周期辉剑 (10430000 / 40000005) do: auto-search
# think 1000100 on the hovering bolts, the HitBulletID child takes the target it found (no target before the 1.15 s life ends:
# they go off straight as before). Damage halved on a private copy of 99832000 (phys 130 -> 65, stamina 60 -> 30, poise 9.5 -> 5),

raw_clone('Bullet', 99832001, CURSE_BU + 1, '[Relic] 腐败眷属的诅咒 毒箭 三支', {'HitBulletID': 99832002, 'sfxId_Bullet': 98960017},
          {'HitBulletID': CURSE_BU + 2, 'autoSearchNPCThinkID': 1000100, 'isNonDependenceMagicForFunnleNum': 1})
raw_clone('AtkParam_Pc', 99832000, CURSE_BU, '[Relic] 腐败眷属的诅咒 毒箭', {'atkPhys': 130, 'atkStam': 60},
          {'atkPhys': 65, 'atkStam': 30, 'atkSuperArmor': 5.0})
raw_clone('Bullet', 99832002, CURSE_BU + 2, '[Relic] 腐败眷属的诅咒 毒箭 追踪',
          {'HitBulletID': 99204009, 'spEffectId0': 20013, 'sfxId_Bullet': 98960017, 'atkId_Bullet': 99832000},
          {'HitBulletID': -1, 'spEffectId0': 20003, 'dist': 15.0, 'atkId_Bullet': CURSE_BU})

# conditional row): while rotting (condition 5) a local row every 3 s fires a mist where the player stands, which stays there 3 s
# and puts a damage tick (12067003, the game's mist tick: phys 5; radius 2.5, rot 21003 = 40, GF-mapped) at 1 / 2 / 3 s, so standing
# still is still one tick a second. Chain = the game's own rot mist (12067002 stationary emitter -> 12067003 ticks) put on the ground
# the way 石槌 cracks are (87000108: from a raised point straight down, hitRadius 0.1 as NightCurse, HitBulletID at the ground).
# The look (FXR 89797060, External(0) stop like the game's stationary looks 440612 / 450012 / 524072) sits on an interval child:
# one more sfx id on a bullet a BehaviorParam_PC points at (or its HitBulletID child) overruns the player-bullet sfx table.
clone(8690200, _R['rot_tick'], '[Relic] 腐败眷属的诅咒 腐败雾', {'motionInterval': 3.0, 'cycleOccurrenceSpEffectId': _R['rot_spawn'], 'isDisableNetSync': 1})
clone(186, _R['rot_spawn'], '[Relic] 腐败眷属的诅咒 腐败雾 伤害', {'behaviorId': CURSE_BU + 3, 'effectEndurance': 0.1, 'isDisableNetSync': 1})
raw_clone('BehaviorParam_PC', 99832000, CURSE_BU + 3, '[Relic] 腐败眷属的诅咒 腐败雾', {'refType': 1, 'refId': 99832000}, {'refId': CURSE_BU + 3})
raw_clone('Bullet', 87000108, CURSE_BU + 3, '[Relic] 腐败眷属的诅咒 腐败雾 找地', {'HitBulletID': 87000109, 'EmittePosType': 2, 'shootAngleXZ': -90,
          'sfxId_Bullet': -1}, {'HitBulletID': CURSE_BU + 4, 'hitRadius': 0.1})
raw_clone('Bullet', 12067002, CURSE_BU + 4, '[Relic] 腐败眷属的诅咒 腐败雾 落点', {'intervalCreateBulletId': 12067003, 'sfxId_Bullet': -1},
          {'life': 0.09, 'atkId_Bullet': 1, 'hitRadius': 0.0, 'hitRadiusMax': 0.0, 'spreadTime': 0.0, 'intervalCreateBulletId': CURSE_BU + 5,
           'intervalCreateTimeMin': 0.06, 'intervalCreateTimeMax': 0.06, 'createLimitGroupId': 0, 'sfxPostureType': 1})
raw_clone('Bullet', 12067002, CURSE_BU + 5, '[Relic] 腐败眷属的诅咒 腐败雾 雾', {'intervalCreateBulletId': 12067003, 'sfxId_Bullet': -1},
          {'life': 3.05, 'sfxId_Bullet': CURSE_ROT_VFX, 'atkId_Bullet': 1, 'hitRadius': 0.0, 'hitRadiusMax': 0.0, 'spreadTime': 0.0,
           'intervalCreateBulletId': CURSE_BU + 6, 'intervalCreateTimeMin': 1.0, 'intervalCreateTimeMax': 1.0, 'createLimitGroupId': 0,
           'sfxPostureType': 1, 'isAiInterruptShootNoDamageBullet': 0})
raw_clone('Bullet', 12067003, CURSE_BU + 6, '[Relic] 腐败眷属的诅咒 腐败雾 伤害', {'spEffectId0': 8690202, 'atkId_Bullet': 12067003},
          {'spEffectId0': 21001, 'hitRadius': 2.5, 'hitRadiusMax': 2.5})   # rot 40 -> 20 a tick (21001)
# every payoff that lasts has a status icon and its own

# conditional rows: displayIconForPermamentEffect as the game's 60767 (icon + vfx come and go with the condition, as 360100)
# (the mist look moved onto the bullets above; this row keeps only the icon and text, and SpEffectVfx 89797060 is gone)
clone(8690200, _R['rot_vfx'], '[Relic] 腐败眷属的诅咒 腐败雾 图标', {'motionInterval': 0.0, 'cycleOccurrenceSpEffectId': -1,
      'iconId': 20297, 'displayIconForPermamentEffect': 1, 'spEffectTextId_1': _R['rot_vfx'], 'spEffectTextId_2': -1, 'secondaryIconId': -1})
# 鲜血: 20 s, 减伤率 +20%, 强韧度 +30%, 异常状态伤害 -20% (*DefDamageRate, as the game's 7037101 on players); 7037101's own
# damage-negation aura 340800 (FXR 4790, commoneffects) and icon 20408
clone(7037101, _R['bleed_buff'], '[Relic] 鲜血的诅咒', dict(
    {f: 0.8 for f in PHYS_CUT + ELEM_CUT}, toughnessDamageCutRate=0.7, effectEndurance=20.0, motionInterval=0.0, vfxId=340800,
    spEffectTextId_1=_R['bleed_buff'], spEffectTextId_2=-1, secondaryIconId=-1,
    **{f'{a}DefDamageRate': 0.8 for a in ('poison', 'disease', 'blood', 'curse', 'freeze', 'sleep', 'madness')}))
# 严霜: while frostbitten (condition 260): 咏唱 +200 virtual dexterity (s8: two rows of +100), 仇恨 -500 (native 8520000.. are -300..-600);

# the first row carries the look: 蓝色泪滴's blue aura 5860 (FXR 330111, commoneffects) and its icon 20407
clone(8330400, _R['frost1'], '[Relic] 严霜的诅咒 咏唱', {'dexterityCancelSystemOnlyAddDexterity': 100, 'invocationConditionsStateChange1': 260, 'spCategory': 0,
                                                       'iconId': 20407, 'vfxId': 5860, 'displayIconForPermamentEffect': 1,
                                                       'spEffectTextId_1': _R['frost1'], 'spEffectTextId_2': -1, 'secondaryIconId': -1})
clone(8330400, _R['frost2'], '[Relic] 严霜的诅咒 咏唱＋仇恨', {'dexterityCancelSystemOnlyAddDexterity': 100, 'targetPriority': -500.0,
                                                          'invocationConditionsStateChange1': 260, 'spCategory': 0})
# 深眠: the game's 陷入催眠时产生催眠雾 mist (12064001: sfx 300215, up to 4 m, sleep only) + 15 s of HP 2% / FP 1% a second, stamina +20
clone(186, _R['sleep_spawn'], '[Relic] 深眠的诅咒 催眠雾', {'behaviorId': CURSE_BU + 4, 'effectEndurance': 0.1, 'isDisableNetSync': 1})
raw_clone('BehaviorParam_PC', 99832000, CURSE_BU + 4, '[Relic] 深眠的诅咒 催眠雾', {'refType': 1, 'refId': 99832000}, {'refId': 12064001})
# (7260901's own vfx 1642000 has no midst: the 回血 aura of 红色结晶露滴 / 解冻丸药 5848, FXR 330401, commoneffects)

clone(7260901, _R['sleep_regen'], '[Relic] 深眠的诅咒 恢复', {'effectEndurance': 15.0, 'motionInterval': 1.0, 'changeHpRate': -1.0, 'changeHpPoint': 0,
                                                       'changeMpRate': -1.0, 'changeMpPoint': 0, 'staminaRecoverChangeSpeed': 10, 'vfxId': 5848,
                                                       'spEffectTextId_1': _R['sleep_regen'], 'spEffectTextId_2': -1})

# 40 s -> 30 s, attack x1.25 -> x1.15, damage taken x1.3 -> x1.2, 技艺冷却 -20% -> -10%; and the howl itself:
# ER's cast look 527051 (commoneffects; rings every 0.2-0.3 s, distortion, radial blur, light; looping, External(0) stop - ER's TAE
# holds it for the howl) held by the 1.5 s row Core puts on (kCurseHowl, the same id as before, so Core is unchanged), which puts
# the buff on every 0.25 s while it lasts (spCategory 20 refreshes the one node). Own vfx category 0, single spawn at the chest.
CURSE_HOWL_VFX = 89797061   # SpEffectVfx, allocated with the task's ids/ (89797060..89797061)
raw_clone('SpEffectVfxParam', 1733000, CURSE_HOWL_VFX, '[Relic] 癫火的诅咒 嘶吼 特效', {'midstSfxId': 527052},
          {'midstSfxId': 527051, 'midstDmyId': 220, 'playCategory': 0, 'playPriority': 0, 'isMidstFullbody': 0})
clone(503501, _R['howl'], '[Relic] 癫火的诅咒 嘶吼', dict(
    effectEndurance=1.5, motionInterval=0.25, cycleOccurrenceSpEffectId=_R['howl_buff'], physicsAttackRate=1.0, iconId=-1,
    spCategory=20, isContractSpEffectLife=0, vfxId=CURSE_HOWL_VFX, spEffectTextId_1=-1, spEffectTextId_2=-1))
clone(503501, _R['howl_buff'], '[Relic] 癫火的诅咒 嘶吼 增益', dict(
    {a: 1.15 for a in ATK}, **{f: 1.2 for f in PHYS_CUT + ELEM_CUT}, effectEndurance=30.0, characterSkillCooldownReduction=0.9,
    targetPriority=500.0, spCategory=20, isContractSpEffectLife=0, vfxId=1733000,   # ER 1733000's own look (FXR 527052, commoneffects)
    spEffectTextId_1=_R['howl'], spEffectTextId_2=-1))
assert next_id[0] == CURSE_BASE + CURSE_N
V37_ROWS['NF-curse v57'] = CURSE_N
# three number lines of attribute points
# (the game's relic rows 7000000 / 7000200 / 7000100, spCategory 10), copies add up: one row per total, Core puts on the largest
# <= the sum (AxSum). Totals are every whole number 1..N (not just the reachable ones), so a later value change up to N/6 a copy
# reuses these rows. The points go into the attributes before the 血量／专注／精力上限 percents multiply; Core already lets
# attributes past 99 (0..255). After the curse block's reserved tail (89798267..279 stay unused).
V61_BASE = 89798280
V61_TOT = {'vig': 72, 'end': 60, 'mnd': 60}
assert next_id[0] <= V61_BASE, next_id[0]
next_id[0] = V61_BASE
for key in V61_AXES:
    ax = AXES[key]; vals = sorted(axis_vals[key]); n = V61_TOT[key]; assert vals and max(vals) * 6 <= n, (key, vals)
    base = alloc(n)
    for t in range(1, n + 1):
        over = dict(ax['clear']); over.update(ax['fn'](t))
        clone(ax['template'], base + t - 1, f'[Relic] {ax["label"]} +{t}', over)
    AXIS_ROWS[key] = dict(kind='sum', totals=list(range(1, n + 1)), base=base)
assert next_id[0] == V61_BASE + sum(V61_TOT.values()) == 89798472, next_id[0]
V37_ROWS['NF-stat v61'] = sum(V61_TOT.values())

# the game's 7012300 (HP 40 % or less: damage x0.84) has no exclusivityId, so copies multiply. 血量偏低时，提升减伤率，并缓慢恢复…
# (NF-7012200, a 特色) put the 24 % row on once (best copy). Now its 减伤 is one row per copy, copies of 7012300 at x0.80, and
# Core puts on rows 1..n for n copies (kLowHpDr, RelicSystem.h Compute); the regen stays the best copy (kNat). Copy 1 keeps the
# game's icon, glow and status text; 2..6 have none (one icon, one line on the status page). NF-7012300 keeps its own rows.
V63_BASE = 89798472
_v63 = LINE['NF-7012200']['allValues']['减伤 %']; assert set(_v63) == {20}, _v63
assert next_id[0] == V63_BASE, next_id[0]
LOWHP_DR = alloc(6)
for _j in range(6):
    _over = {k: round(1 - _v63[0] / 100, 6) for k in CUT8}
    if _j: _over.update(iconId=-1, vfxId=-1, spEffectTextId_1=-1)
    clone(7012300, LOWHP_DR + _j, f'[Relic] 低血减伤 {_v63[0]:g}% #{_j + 1}', _over)
assert next_id[0] == V63_BASE + 6, next_id[0]
V37_ROWS['NF-7012200 v63'] = 6
# the 潜在能力 card 8972453 leaves the purple pools and becomes this
# 特色 (no grades, no numbers, copies count once). Its marker = a copy of 锻造之路's 8972433 (no effect, isDisableNetSync 1, self only);
# Core QuestSystem.h jiahao::Tick counts parries while the old card or this marker is on (quest board 14, the four weapons unchanged).
assert next_id[0] == JIAHAO_MARK, next_id[0]
assert alloc(1) == JIAHAO_MARK
clone(8972433, JIAHAO_MARK, '[Relic] 任务：嘉豪之路', {})
assert next_id[0] == JIAHAO_MARK + 1, next_id[0]
V37_ROWS['NQ-jiahao-road v64'] = 1
# 格斗术 88／香水瓶 89 进短兵类（在文首）。两种各一套〈武器大类〉每件行（／的 6 个值 × 6 件，8160000 只改类型号，
# 和别的类型最后的样子相同）和三件行（短剑的 7080000，wepTypeTrigger 改类型号，同条只算最好一件，6 个值），排在号段最后，前面的号都不动。

V66_BASE = 89798479
assert next_id[0] == V66_BASE, next_id[0]
_v66v = sorted(set(LINE['NF-7330000']['values'])); _v66c = sorted(set(LINE['NF-7080000']['values']))
assert _v66v == [6, 8, 12, 14, 16, 18] and len(_v66c) == 6, (_v66v, _v66c)
for _t in V66_TYPES:
    axis(f'atk_class_{_t}', 'copy', 8160000, up(ATK), clear={'triggerOnWepType': _t}, label='短兵类')
    axis(f'c3_{_t}', 'sum', THREE[1], up(ATK), clear={'wepTypeTrigger': _t}, label='三件短兵类')
    _b = alloc(len(_v66v) * 6)
    for _i, _v in enumerate(_v66v):
        for _k in range(6):
            _o = {'triggerOnWepType': _t}; _o.update(up(ATK)(_v))
            clone(8160000, _b + _i * 6 + _k, f'[Relic] 短兵类 {_v:g} #{_k + 1}', _o)
    AXIS_ROWS[f'atk_class_{_t}'] = dict(kind='copy', values=_v66v, base=_b); axis_vals[f'atk_class_{_t}'] = set(_v66v)
    _b = alloc(len(_v66c))
    for _i, _v in enumerate(_v66c):
        _o = {'wepTypeTrigger': _t}; _o.update(up(ATK)(_v))
        clone(THREE[1], _b + _i, f'[Relic] 三件短兵类 +{_v:g}', _o)
    AXIS_ROWS[f'c3_{_t}'] = dict(kind='sum', totals=_v66c, base=_b); axis_vals[f'c3_{_t}'] = set(_v66c)
assert next_id[0] == V66_BASE + 84, next_id[0]
V37_ROWS['〈武器大类〉 格斗术／香水瓶 v66'] = 84

# stamina use while a weapon of the class is in hand (the left or right hand's current weapon): 5 % per copy, at most 3 copies.
# Three copies of 6850600 (Increased Stamina Use: spCategory 10, saveCategory -1, no icon) with consumeStaminaRate 0.95 / 0.90 / 0.85,
# local only (isDisableNetSync 1: Core puts it on and takes it off with the weapon in hand). Core puts on kClassStamRow + n - 1 for n copies
# of the class in hand (RelicSystem.h). Allocated last, nothing above moves.
V67_BASE = 89798563
assert next_id[0] == V67_BASE, next_id[0]
assert alloc(3) == V67_BASE
assert fields(6850600)['consumeStaminaRate'] > 1 and fields(6850600).get('saveCategory', -1) == -1, fields(6850600)
for _k in range(3):
    clone(6850600, V67_BASE + _k, f'[Relic] 〈武器大类〉精力消耗 -{5 * (_k + 1)}%',
          {'consumeStaminaRate': round(1 - 0.05 * (_k + 1), 6), 'isDisableNetSync': 1})
assert next_id[0] == V67_BASE + 3, next_id[0]
V37_ROWS['〈武器大类〉 精力消耗 v67'] = 3
CLASS_STAM_ROW, CLASS_STAM_N = V67_BASE, 3
# Local player only. Use the native category-10 relic templates. Replace, do not multiply, the donor's 1.10 flask rate.
assert next_id[0] == 89798566, next_id[0]
eng_rows('stamina', '精力上限', 7610600, ['maxStaminaRate'], 101, 140, {'isDisableNetSync': 1})
eng_rows('heal', '治疗效果', 7611400, ['changeHpEstusFlaskCorrectRate', 'hpRecoverRate'], 101, 120, {'isDisableNetSync': 1})
assert ENGINE['heal']['base'] == 89798606 and next_id[0] == 89798626, next_id[0]
# v71：原有行号不动。治疗 15 × 1.5% 四舍五入到 23%，余下 97 行给精力。
eng_rows('stamina2', '精力上限', 7610600, ['maxStaminaRate'], 141, 237, {'isDisableNetSync': 1})
eng_rows('heal2', '治疗效果', 7611400, ['changeHpEstusFlaskCorrectRate', 'hpRecoverRate'], 121, 123, {'isDisableNetSync': 1})
assert ENGINE['heal2']['base'] == 89798723 and next_id[0] == 89798726, next_id[0]
# distance: own copies of the weapon affix rows 8340100..102 (bowDistRate 30/40/50), so a weapon carrying the affix and the relic never share
# an id. Core puts on one row for the best grade worn (RelicSystem.h). Allocated last, nothing above moves.
_v74 = LINE['NF-8340000']['values']; _r = AXIS_ROWS['atk_shoot']; _ax = AXES['atk_shoot']
assert _v74 == [6, 8, 12, 14, 16, 18] and _r['kind'] == 'copy' and _r['values'] == [5, 8, 10, 12, 13, 15], (_v74, _r)
for _i, _v in enumerate(_v74):
    for _k in range(6):
        _over = dict(_ax['clear']); _over.update(_ax['fn'](_v))
        reclone(_ax['template'], _r['base'] + _i * 6 + _k, f'[Relic] {_ax["label"]} {_v:g} #{_k + 1}', _over)
AXIS_ROWS['atk_shoot'] = dict(kind='copy', values=list(_v74), base=_r['base']); axis_vals['atk_shoot'] = set(_v74)
V37_ROWS['atk_shoot v74'] = 36
SHOOT_DIST_ROW = alloc(3); assert SHOOT_DIST_ROW == 89798726, SHOOT_DIST_ROW
for _k in range(3): clone(8340100 + _k, SHOOT_DIST_ROW + _k, f'[Relic] 射击 距离递减 -{30 + 10 * _k}%', {})
assert next_id[0] == 89798729, next_id[0]
V37_ROWS['射击 距离递减 v74'] = 3
(OUT / 'hks_ids.json').write_text(json.dumps(HKS, ensure_ascii=False, indent=1), encoding='utf-8')
total = next_id[0] - BASE
summary = [f'base={BASE} next={next_id[0]} rows={len(rows)} span={total}']
for k, v in AXIS_ROWS.items(): summary.append(f'axis {k} {v["kind"]} n={len(v.get("totals") or v.get("values"))*(1 if v["kind"]=="sum" else 6)} base={v["base"]}')
for k, v in COND.items(): summary.append(f'cond {k} roots={v["roots"]} closure={v["closure"]} rate={v["rateRows"]} clones={ {kk: vv for kk, vv in v["clones"].items()} }')
summary.append(f'v20 holes freed={HOLES_FREED} left={HOLES_LEFT} bullets={V20_BULLETS}')
for k, v in V20_ROWS.items(): summary.append(f'v20 {k} rows={v}' + (f' totals={len(LINE[k]["effect"]["totals"])}' if 'totals' in LINE[k]['effect'] else ''))
for k, v in V35_ROWS.items(): summary.append(f'v35 {k} rows={v}')
for k, v in V37_ROWS.items(): summary.append(f'v37 {k} rows={v}')
summary.append('not implemented: ' + ', '.join(e['id'] for e in cat_lines if not e['impl']))
(OUT / 'summary.txt').write_text('\n'.join(summary) + '\n', encoding='utf-8')

catalog = OrderedDict(schema='EldenNR.RelicCatalog.v1', base=BASE, span=total, lines=cat_lines,
                      axes={k: dict(AXIS_ROWS[k], label=AXES[k]['label'], cap=AXES[k]['cap']) for k in AXIS_ROWS},
                      classes=CLASSES, core=r21['core'], settlement=r21['settlement'], nightlordLines=r21['nightlordLines'],
                      shopCouponMark=SHOP_COUPON_MARK, strongFoeMark=dict(id=STRONG_MARK, stateInfo=STRONG_STATE))
(OUT / 'relic_catalog.json').write_text(json.dumps(catalog, ensure_ascii=False, indent=1), encoding='utf-8')
(OUT / 'reg-config.json').write_text(json.dumps(dict(schemaVersion=2, conflictPolicy='error', operations=rows), ensure_ascii=False, indent=1), encoding='utf-8')
print('\n'.join(summary[:3])); print(f'lines={len(cat_lines)} impl={sum(e["impl"] for e in cat_lines)} rows={len(rows)} span={total}')
exec(open(HERE / 'emit_cpp.py', encoding='utf-8').read())
