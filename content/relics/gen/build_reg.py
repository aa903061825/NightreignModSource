# Full regulation config for the relic system: catalog rows (build_catalog.py) + M0 bits + native relic sources off.
#   - SpEffect 89779904 (HKS marker: ult gauge full) / 89779912 (its attack payload), as M0
#   - LobbyMenuParam 1030 (遗物仪式) and ActionButtonParam 6902 kept (M0 hid them): their script opens our page
# - ItemLotParam_map: every slot pointing at ItemTable 45000/45010/45020/47001..47033 -> empty, weight kept (结算)
# - ShopLineupParam: relics (equipType 4), 情景原石 (5) and vessels (goods = AntiqueStandParam.goodsId) -> eventFlag_forRelease 19008811 (小壶商店)
# Rows are edited as clone-with-overrides + remove the original (the CLI has no in-place edit); every clone pins the
# fields it changes so a moved base fails instead of editing something else.
import json, hashlib, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
IMPL = HERE.parent
BASE = IMPL / 'base/regulation.bin'
NEVER = 19008811
RELIC_TABLES = {45000, 45010, 45020, 47001, 47002, 47010, 47011, 47020, 47021, 47022, 47030, 47031, 47032, 47033}

def load(p): return json.load(open(p, encoding='utf-8'))
ops = load(IMPL / 'out' / 'reg-config.json')['operations']
ops += load(IMPL / 'design/markers.json')['operations']

def edit(param, rid, pins, overrides):
    ops.append({'type': 'cloneMatchingRow', 'targetParam': param, 'sourceParam': param, 'sourceRowId': rid,
                'sourceFieldMatches': pins, 'targetRowId': rid, 'allowDuplicateTargetId': True,
                'insertion': 'after-target-id-group', 'fieldOverrides': overrides})
    ops.append({'type': 'removeRow', 'targetParam': param, 'rowId': rid, 'occurrence': 0, 'expectedFields': pins})

lots = load(IMPL / 'data' / 'v48-ItemLotParam_map.json')['rows']
nlot = nslot = 0
for r in lots:
    f = r['fields']; pins = {}; over = {}
    for k in range(1, 9):
        if f[f'lotItemCategory0{k}'] == 7 and f[f'lotItemId0{k}'] in RELIC_TABLES:
            pins[f'lotItemId0{k}'] = f[f'lotItemId0{k}']; pins[f'lotItemCategory0{k}'] = 7
            over[f'lotItemId0{k}'] = 0; over[f'lotItemCategory0{k}'] = 0
    if pins: edit('ItemLotParam_map', r['id'], pins, over); nlot += 1; nslot += len(pins) // 2

stands = load(IMPL / 'data' / 'v42-AntiqueStandParam.json')['rows']
vessel_goods = {s['fields']['goodsId'] for s in stands if s['fields']['goodsId'] > 0}
shop = load(IMPL / 'data' / 'v48-ShopLineupParam.json')['rows']
nshop = {4: 0, 5: 0, 'vessel': 0}
# 10100 肮脏相框 (relic 10001) stays listed: its only source, and m10 event 100003300 needs it held for the 复仇者 unlock

KEEP_LISTED = {10100}
for r in shop:
    f = r['fields']; t = f['equipType']
    kind = t if t in (4, 5) else 'vessel' if t == 3 and f['equipId'] in vessel_goods else None
    if kind is None or r['id'] in KEEP_LISTED: continue
    edit('ShopLineupParam', r['id'], {'equipType': t, 'equipId': f['equipId'], 'eventFlag_forRelease': f['eventFlag_forRelease']}, {'eventFlag_forRelease': NEVER})
    nshop[kind] += 1

# the shared level cap 15 -> 30 (PlayerCommonParam row 0 +0x6E, read as s16 by the exe; Core holds each
# hero to its own cap with the price hook). HeroStatus: every template with full 1/2/12/15 anchors gets Lv26 and Lv30 rows
# (base+4 / base+5, both free): stats go on along the Lv12->15 slope (a broken Lv12 falls back to Lv2->15), at most 127 (s8);
# abilityReinforce 25 at both (0x140EA8F19 / the 26-slot origin array stop at n25), revenantSpiritReinforce 25 / 29,
# executorBeastReinforce 14 (frozen). ReinforceParamWeapon n15..25 for the eight skill families: the scaled fields go on
# along the n13->14 step, 8800 (执行者) stays at n14; materialSetId stays 14. SpEffect 290015..290029 (三家人) by 1+0.10n
# HP / stamina, 1+0.12n attack.
def clone(param, src, pins, tid, over):
    ops.append({'type': 'cloneMatchingRow', 'targetParam': param, 'sourceParam': param, 'sourceRowId': src,
                'sourceFieldMatches': pins, 'targetRowId': tid, 'insertion': 'after-target-id-group', 'fieldOverrides': over})
edit('PlayerCommonParam', 0, {'unknownByte_3': 15, 'unknownByte_4': 0}, {'unknownByte_3': 30})
STATS = ['statVigor', 'statMind', 'statEndurance', 'statStrength', 'statDexterity', 'statIntelligence', 'statFaith', 'statArcane']
hero = {r['id']: r['fields'] for r in load(IMPL / 'data' / 'v52-HeroStatusParam.json')['rows']}
bases = sorted(b for b in hero if hero[b]['totalLevel'] == 1 and all(b + k in hero for k in (1, 2, 3))
               and [hero[b + k]['totalLevel'] for k in range(4)] == [1, 2, 12, 15])
assert len(bases) == 27 and not any(b + 4 in hero or b + 5 in hero for b in bases), bases
nhero = 0
for b in bases:
    l2, l12, l15 = hero[b + 1], hero[b + 2], hero[b + 3]
    for k, lv, ab, rv in ((4, 26, 25, 25), (5, 30, 25, 29)):
        over = {'totalLevel': lv, 'abilityReinforce': ab, 'revenantSpiritReinforce': rv, 'executorBeastReinforce': 14}
        for s in STATS:
            slope = (l15[s] - l12[s]) / 3 if l12[s] >= l2[s] else (l15[s] - l2[s]) / 13
            over[s] = max(l15[s], min(127, round(l15[s] + (lv - 15) * slope)))
        clone('HeroStatusParam', b + 3, {'totalLevel': 15, 'abilityReinforce': 14}, b + k, over); nhero += 1
reinf = {r['id']: r['fields'] for r in load(IMPL / 'data' / 'v52-ReinforceParamWeapon.json')['rows']}
SCALED = ['physicsAtkRate', 'magicAtkRate', 'fireAtkRate', 'thunderAtkRate', 'darkAtkRate', 'baseAtkRate', 'staminaGuardDefRate', 'correctSpellScalingRate']
nreinf = 0
for fam in (8000, 8200, 8500, 8700, 8800, 9100, 9200, 9900):
    assert all(fam + n in reinf for n in range(15)) and not any(fam + n in reinf for n in range(15, 30)), fam
    a, z = reinf[fam + 13], reinf[fam + 14]
    for n in range(15, 26):
        over = {'maxReinforceLevel': n, 'materialSetId': z['materialSetId']}
        if fam != 8800:
            for f in SCALED:
                if z[f] != a[f]: over[f] = round(float(z[f]) + (n - 14) * (z[f] - a[f]), 4)
        clone('ReinforceParamWeapon', fam + 14, {'maxReinforceLevel': 14}, fam + n, over); nreinf += 1
spirit = load(IMPL / 'data' / 'x' / 'sp-290014.json')['rows'][0]['fields']
assert abs(spirit['maxHpRate'] - 2.4) < 1e-4 and abs(spirit['physicsAttackRate'] - 2.68) < 1e-4
for n in range(15, 30):
    hp, atk = round(1 + 0.10 * n, 4), round(1 + 0.12 * n, 4)
    clone('SpEffectParam', 290014, {'maxHpRate': spirit['maxHpRate'], 'physicsAttackRate': spirit['physicsAttackRate']}, 290000 + n,
          {'maxHpRate': hp, 'maxStaminaRate': hp, 'physicsAttackRate': atk, 'magicAttackRate': atk, 'fireAttackRate': atk,
           'thunderAttackRate': atk, 'darkAttackRate': atk})
print(f'M6: cap 30, hero anchors {nhero}, reinforce {nreinf}, spirit 15')


# (7037000, stateInfo 2065) works through the prayer itself: 30 vanilla buff prayers carry Magic refCategory10 2 / refId10 7037001
# (+19 % physical, 60 s, needs 2065), and their cast animation (TAE member a4NN, NN = Magic.refType) fires slot 10 with a
# Type64 CastHighlightedMagic RefType 9 event. No port carries it, and CHDF's Fire's Deadly Sin put its own row in slot 10.

#   7900 Fire's Deadly Sin (a424: RefType 2 in 45011/45111, 5 in 45010/45110) -> slots 3 and 6
#   7476 Electrocharge (a442: RefType 4 in 45011/45111, 5 in 45010/45110)      -> slots 5 and 6
#   7461 Rotten Armament (a553: RefType 0 and 1, only in 45110)                  -> slot 2
# 7441 Pledged Blade (a629), 7444 Blessed Aeonia (a446) fire slot 1 only, 7445 Frenzyflame Armament (a632) has no free slot in
# 45110: Core does those (below).
SELF_PRAYER = {7900: (3, 6), 7476: (5, 6), 7461: (2,)}
for mid, slots in SELF_PRAYER.items():
    edit('Magic', mid, {f: v for s in slots for f, v in ((f'refCategory{s}', 0), (f'refId{s}', -1))},
         {f: v for s in slots for f, v in ((f'refCategory{s}', 2), (f'refId{s}', 7037001))})
print(f'self-prayer hook: {sorted(SELF_PRAYER)}')
# the payload 7037001 (only
# this relic uses it) also cuts poise damage taken by 20 %. the spells whose cast never fires an empty slot (vanilla buff
# sorceries 4460 / 4470 / 4490 fire RefType 0 only; ports 7441 / 7444 / 7445 / 12010005) get it from Core instead (build_catalog
# SELF_BUFF_ROWS -> kSelfBuffRow, out/RelicBuffs.inc); the previous slot-10 refs on the sorceries are gone (they never fired).
edit('SpEffectParam', 7037001, {'toughnessDamageCutRate': 1}, {'toughnessDamageCutRate': 0.8})
print('self-buff payload poise -20%')

# 商店 two goods and their lineup rows (gen/shop_ids.py). Both rows start hidden
# (release NEVER); Core shows them in a run (core/RelicShop.inc) and writes the 刷新商品 price (0 free / 10,000 paid).
#   刷新商品 = the 命运轮盘 ticket 7500300 (never used, Core takes it off at once) with the 商人账本 icon (Goods 45021)
#   轮盘券   = Abyss's usable 金色种子 7500100 (use animation 65, SpEffect on use) with the ticket's icon; using it puts the
#              marker on (build_catalog SHOP_COUPON_MARK), Core opens one free 命运轮盘 spin. Up to 9 held.
exec(open(HERE / 'shop_ids.py', encoding='utf-8').read())
coupon_mark = load(IMPL / 'out' / 'relic_catalog.json')['shopCouponMark']
def add(param, src, pins, tid, over, name):
    ops.append({'type': 'cloneMatchingRow', 'targetParam': param, 'sourceParam': param, 'sourceRowId': src,
                'sourceFieldMatches': pins, 'targetRowId': tid, 'targetRowName': name, 'insertion': 'after-target-id-group',
                'fieldOverrides': over})
# own icons 32008 刷新商品 / 32009 轮盘券 (32010 = the 命运轮盘 ticket 7500300 itself; thin-ice-shop task scripts/make_shop_ops.py)
add('EquipParamGoods', 7500300, {'goodsType': 14, 'refCategory': 0, 'goodsUseAnim': 0}, SHOP_REFRESH_GOODS,
    {'iconId': 32008, 'sortId': 40771}, '[Relic shop] 刷新商品')
add('EquipParamGoods', 7500100, {'goodsUseAnim': 65, 'refCategory': 2, 'refId_default': -1, 'isConsume': 1}, SHOP_COUPON_GOODS,
    {'refId_default': coupon_mark, 'level2RefId': coupon_mark, 'level3RefId': coupon_mark, 'iconId': 32009, 'sortId': 40772,
     'maxNum': 9, 'rarity': 3}, '[Relic shop] 轮盘券')
FAMS = ('Common', 'Common Deep', 'Rare village', 'Rare village Deep', 'Great Hollow', 'Great Hollow Deep', 'Legendary', 'Final')
row_pins = {'equipId': 7500300, 'equipType': 3, 'value': 0}
for f, rid in enumerate(SHOP_ENTRY_ROW):
    add('ShopLineupParam', SHOP_TEMPLATE_ROW, row_pins, rid, {'equipId': SHOP_REFRESH_GOODS, 'value': 0, 'sellQuantity': 1,
        'eventFlag_forStock': SHOP_ENTRY_COUNTER, 'eventFlag_forRelease': NEVER}, f'[{FAMS[f]} - Relic shop] 刷新商品')
for f, rid in enumerate(SHOP_COUPON_ROW):
    if not rid: continue
    add('ShopLineupParam', SHOP_TEMPLATE_ROW, row_pins, rid, {'equipId': SHOP_COUPON_GOODS, 'value': SHOP_COUPON_PRICE,
        'sellQuantity': SHOP_COUPON_STOCK, 'eventFlag_forStock': SHOP_COUPON_COUNTER[f // 2], 'eventFlag_forRelease': NEVER},
        f'[{FAMS[f]} - Relic shop] 轮盘券')
print(f'shop v18: goods {SHOP_REFRESH_GOODS}/{SHOP_COUPON_GOODS}, marker {coupon_mark}, entry rows {len(SHOP_ENTRY_ROW)}, '
      f'coupon rows {sum(1 for r in SHOP_COUPON_ROW if r)}')
# 油脂栏位: copies of the 稀有村落 伤龙油脂 row (price, no limit, no counter), hidden; Core rolls a grease into each per batch
GREASE_PINS = {'equipId': 1480, 'equipType': 3, 'value': 2400, 'sellQuantity': -1, 'eventFlag_forStock': 0, 'eventFlag_forRelease': 0}
for f, rids in enumerate(SHOP_GREASE_ROW):
    for k, rid in enumerate(rids):
        over = {'equipId': SHOP_GREASE_GOODS[k], 'eventFlag_forRelease': NEVER}
        if SHOP_GREASE_GROUP[f] != 1010: over['unknown_3c'] = SHOP_GREASE_GROUP[f]   # the merchant's own consumables group
        add('ShopLineupParam', SHOP_GREASE_TEMPLATE_ROW, GREASE_PINS, rid, over, f'[{FAMS[f]} - Relic shop] 油脂 {k + 1}')
print(f'shop v36: grease rows {sum(map(len, SHOP_GREASE_ROW))}')
# 一掷千金: the 命运轮盘 ticket row in every merchant's list (gen/shop_ids.py SHOP_WHEEL_ROW), hidden; Core shows it with the engine
WHEEL_PINS = {'equipId': 7500300, 'equipType': 3, 'value': 0, 'sellQuantity': -1, 'eventFlag_forStock': 0, 'eventFlag_forRelease': 0}
for f, rid in enumerate(SHOP_WHEEL_ROW):
    if not rid: continue
    add('ShopLineupParam', SHOP_TEMPLATE_ROW, WHEEL_PINS, rid, {'eventFlag_forRelease': NEVER}, f'[{FAMS[f]} - Relic shop] 命运轮盘')
print(f'shop v44: wheel rows {sum(1 for r in SHOP_WHEEL_ROW if r)}')


# The slot carriers Core fills when it makes a shelf (template = a merchant fixed recipe, all fields rewritten
# at run time) and one single-result table per skill / affix / spell a shop weapon can draw.
sw = load(IMPL / 'out' / 'shop-weapons.json')
T = sw['templates']
for name, (start, count) in sw['slots']['perFamily'].items():
    for j in range(count):
        add('EquipParamCustomWeapon', T['cw'], {'targetWeaponId': 8020000, 'swordArtsTableId': 103}, sw['slots']['base'] + start + j,
            {}, f'[Relic shop] weapon slot {name} {j}')
for tid, o in sw['singles']['sa']:
    add('SwordArtsTableParam', T['sa'], {'swordArtsId': 100, 'chanceWeight': 100}, tid, {'swordArtsId': o}, f'[Relic shop] skill {o}')
for tid, o in sw['singles']['ae']:
    add('AttachEffectTableParam', T['ae'], {'attachEffectId': 8200200, 'chanceWeight': 100}, tid, {'attachEffectId': o}, f'[Relic shop] affix {o}')
for tid, o in sw['singles']['mg']:
    add('MagicTableParam', T['mg'], {'magicId': 4360, 'chanceWeight': 100}, tid, {'magicId': o}, f'[Relic shop] spell {o}')
print(f'shop v19: slots {sw["slots"]["total"]}, singles ' + ', '.join(f'{p} {len(v)}' for p, v in sw['singles'].items()))
# 商店武器＝可掉落武器 new carriers for the droppable weapons a merchant lacked (930600200 up, copies of the
# weapon's own carrier; common merchants without affix slots 4..6) and the weapon rows re-pointed to spread each colour evenly
# (equipId only: price, stock flags, sets and order stay).
for n in sw['newCarriers']:
    add('EquipParamCustomWeapon', n['source'], n['pins'], n['id'], n['overrides'], n['name'])
for rid, before, after in sw['rowEdits']:
    edit('ShopLineupParam', rid, {'equipType': 6, 'equipId': before}, {'equipId': after})
print(f'shop v32: new carriers {len(sw["newCarriers"])}, weapon rows re-pointed {len(sw["rowEdits"])}')

sha = hashlib.sha256(BASE.read_bytes()).hexdigest()
cfg = {'schemaVersion': 2, 'conflictPolicy': 'error', 'expectedInputSha256': sha, 'operations': ops}
out = IMPL / 'reg/full-config.json'
out.parent.mkdir(exist_ok=True)
out.write_text(json.dumps(cfg, ensure_ascii=False, indent=1), encoding='utf-8')
print(f'ops={len(ops)} itemlot_rows={nlot} slots={nslot} shop={nshop} base={sha[:8]} -> {out}')
