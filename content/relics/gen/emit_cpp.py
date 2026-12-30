# Runs at the end of build_catalog.py (exec'd in its namespace): Core and Abyss C++ tables.
# 〈武器大类〉 regrouped; files and settings.ini keep the old class numbers (build_catalog)
def stored_var_cpp():
    return ['// 〈武器大类〉 regrouped (短兵 刀剑 大剑 斧槌 长柄 弓弩 法器 盾 火把): files / settings.ini keep the old numbers -',
            '// old 拳爪 3 and 软鞭 4 read as 短兵, old 刀剑 0 as 刀剑, 大剑 is written as 9 (an older build sees 9 as 非常规, never as another class)',
            'inline constexpr const char* kStoredVarFid[' + str(len(V66_STORED_FIDS)) + '] = {' + ','.join('"' + f + '"' for f in V66_STORED_FIDS) + '};',
            'inline constexpr unsigned char kVarFromStored[' + str(len(V66_FROM_STORED)) + '] = {' + ','.join(map(str, V66_FROM_STORED)) + '};',
            'inline constexpr unsigned char kVarToStored[' + str(len(V66_TO_STORED)) + '] = {' + ','.join(map(str, V66_TO_STORED)) + '};',
            'inline bool StoredVarLine(const char* fid) noexcept {',
            '    if (!fid) return false;',
            '    for (const char* f : kStoredVarFid) { const char* a = f; const char* b = fid; while (*a && *a == *b) { ++a; ++b; } if (!*a && !*b) return true; }',
            '    return false;',
            '}',
            'inline unsigned VarFromStored(const char* fid, unsigned v) noexcept { return StoredVarLine(fid) && v < sizeof kVarFromStored ? kVarFromStored[v] : v; }',
            'inline unsigned VarToStored(const char* fid, unsigned v) noexcept { return StoredVarLine(fid) && v < sizeof kVarToStored ? kVarToStored[v] : v; }']

AX_KEYS = list(AXIS_ROWS.keys())
AX_INDEX = {k: i for i, k in enumerate(AX_KEYS)}
ids, nat, sets, axidx, conds, axvals, trigs, condtot = [], [], [], [], [], [], [], []
def class_stam_cpp():   # 提升〈武器大类〉的攻击力 lowers stamina use while a weapon of the class is in hand
    e = next(x for x in cat_lines if x['id'] == 'NF-7330000'); vs = e['effect']['variants']
    assert e['effect']['type'] == 'axis_class' and vs, e['effect']['type']
    sets, types = [], []
    for v in vs:
        ts = [int(a[len('atk_class_'):]) for a in v['axes']]; assert ts and all(a.startswith('atk_class_') for a in v['axes']), v
        sets.append((len(types), len(ts))); types.extend(ts)
    assert len(types) == len(set(types)), types
    return ['// 提升〈武器大类〉的攻击力 (NF-7330000): while the active left or right weapon is of the class (variant v: kClassStamTypes[kClassStamSet[v]],',
            '// raw wepType), Core puts on kClassStamRow + n - 1 for n = copies of that class equipped (max kClassStamN): stamina use -5 % per copy',
            f'inline constexpr std::uint32_t kClassStamRow = {CLASS_STAM_ROW}u; inline constexpr unsigned kClassStamN = {CLASS_STAM_N}, kClassStamVars = {len(sets)};',
            'inline constexpr Range kClassStamSet[kClassStamVars] = {' + ','.join(f'{{{o},{n}}}' for o, n in sets) + '};',
            'inline constexpr std::uint16_t kClassStamTypes[] = {' + ','.join(str(t) for t in types) + '};']
def push_ids(lst):
    off = len(ids); ids.extend(lst); return (off, len(lst))
CORE_EFF = {'revive': 5, 'hks370': 6, 'hks369': 6, 'sortie2101': 7, 'trigger': 8, 'outpost': 9, 'item': 10, 'bubble': 11, 'flaskbuff': 12, 'allydown': 13}
cpp_lines = []
def CDIR(e):
    ax = e['effect'].get('axis') or ''
    if e['slot'] == 0: return -1
    if e['budget'] in (1, 2): return 0
    if ax.startswith('dr_'): return 1
    if ax in ('hp', 'fp', 'st', 'flask') or ax in V61_AXES or e['id'] in ('NF-three-shields-hp', 'NF-three-catalysts-fp'): return 2
    if ax in ('cooldown', 'ult'): return 3
    return -1
for e in cat_lines:
    ef = e['effect']; t = ef['type']; a = 0; nvar = 1
    if t == 'native':
        a = len(nat); nvar = len(ef['variants'])
        for v in ef['variants']:
            for g in range(1, 7): nat.append(push_ids(v['sp'][g]))
        eff = 1
    elif t == 'cond':
        a = len(conds); r = ef['roots']; cl = ef['clones']
        ro = push_ids(r)[0]
        co = len(ids)
        if cl:
            for k in range(2, 7): ids.extend(cl[k])
        to, nt = len(condtot), len(ef.get('totals') or ())
        pc = ef.get('perCopy')
        if pc:   # 叠加: kIds[cloneOff + (x * 6 + j) * n + k] = root k for the j-th copy of value kCondTot[totOff + x] (value x2, ascending)
            nt = len(pc['values'])
            for row in pc['ids']:
                assert len(row) == 6
                for c in row: assert len(c) == len(r); ids.extend(c)
            condtot.extend(int(round(v * 2)) for v in pc['values'])
        elif nt:   # 相加: kIds[cloneOff + t * n + k] = root k of the copy for total kCondTot[totOff + t] (value x2, ascending)
            for x in ef['byTotal']: assert len(x) == len(r); ids.extend(x)
            condtot.extend(int(round(v * 2)) for v in ef['totals'])
        conds.append((ro, len(r), 2 if pc else 1 if cl else 0, co, to, nt)); eff = 2
    elif t == 'axis':
        a = AX_INDEX[ef['axis']]; eff = 3
    elif t == 'axis_class':
        a = len(sets); nvar = len(ef['variants'])
        for v in ef['variants']:
            off = len(axidx); axidx.extend(AX_INDEX[x] for x in v['axes'] if x in AX_INDEX); sets.append((off, len(axidx) - off))
        eff = 4
    elif t == 'core':
        eff = CORE_EFF[ef['mech']]
        if ef['mech'] == 'sortie2101':
            a = len(nat); nvar = len(ef['variants'])
            for _, sp in ef['variants']:
                for g in range(1, 7): nat.append(push_ids([sp]))
        if ef['mech'] in ('hks370', 'hks369'):   # kNat[a + k - 1] = the marker for k copies
            a = len(nat)
            for k in range(6): nat.append(push_ids([ef['markers'][k]]))
        if ef['mech'] in ('outpost', 'item'): a = ef['which']   # kOutpost[a] / 0 补发 1 拾取
        if ef['mech'] == 'trigger':              # kTrig[a + grade - 1]
            a = len(trigs)
            for g in range(1, 7): trigs.append(ef['trig'].get(g, (0, 0, 0)))
    else:
        eff = 0
    gm = sum(1 << (g - 1) for g in e['grades'])
    cpp_lines.append((e['id'], e['colour'], e['slot'], e['budget'], gm, eff, nvar, (2 if e.get('pool') is False else 1) if e['impl'] else 0, a, CDIR(e), e['slots']))
ax_rows = []
for k in AX_KEYS:
    r = AXIS_ROWS[k]; vals = r.get('totals') or r.get('values'); off = len(axvals)
    axvals.extend(int(round(v * 2)) for v in vals)
    cap = AXES[k]['cap']
    ax_rows.append((k, 0 if r['kind'] == 'sum' else 1, r['base'], off, len(vals), int(cap * 2) if cap else -1))
val2 = []
for e in cat_lines:
    vs = e['values'] or [None] * 6
    for g in range(6):
        x = vs[g] if g < len(vs) else None
        val2.append(int(round(x * 2)) if x is not None else 0)
def arr(name, typ, items, per=24):
    s = [f'inline constexpr {typ} {name}[] = {{']
    for i in range(0, len(items), per): s.append(' ' + ','.join(str(x) for x in items[i:i + per]) + ',')
    if not items: s.append(' 0,')
    s.append('};'); return '\n'.join(s)
h = ['#pragma once', '// Generated by gen/build_catalog.py from r21-lines.json (遗物大改). Do not edit.',
     '#include <cstdint>', 'namespace relic_cat {',
     f'inline constexpr unsigned kLines = {len(cpp_lines)}, kAxes = {len(ax_rows)}, kBase = {BASE}, kSpan = {total};',
     'enum : std::uint8_t { EffNone, EffNative, EffCond, EffAxis, EffAxisSet, EffRevive, EffHks, EffSortie2101, EffTrigger, EffOutpost, EffItem, EffBubble, EffFlaskBuff, EffAllyDown };',
     'enum : std::uint8_t { AxSum, AxCopy };',
     'struct Range { std::uint16_t off, n; };',
     '// colour 4 = a number (numbers have no colour); slot = where it rolls, slots = where it is legal (bit 0 特色, bit 1 数值)',
     'struct Line { const char* fid; std::uint8_t colour, slot, budget, grades, eff, nvar, impl; std::uint16_t a; std::int8_t dir; std::uint8_t slots; };',
     'struct Axis { const char* key; std::uint8_t kind; std::uint32_t base; std::uint16_t off, n; std::int16_t cap2; };',
     '// nTot > 0: the copies add up (相加): Core sums kVal2 over the copies and puts on the roots of total t = the largest kCondTot[totOff + t] <= the sum',
     '// stacks 2 (相乘): one row set per copy, the game multiplies them: the j-th copy of value kCondTot[totOff + x] -> kIds[cloneOff + (x * 6 + j) * n + k]',
     'struct Cond { std::uint16_t rootOff; std::uint8_t n, stacks; std::uint16_t cloneOff, totOff, nTot; };',
     'struct Trig { std::uint32_t trigger, sentinel, ms; };',
     'inline constexpr Trig kTrig[] = {' + (','.join('{%d,%d,%d}' % t for t in trigs) or '{0,0,0}') + '};',
     arr('kIds', 'std::uint32_t', ids),
     'inline constexpr Range kNat[] = {' + ','.join(f'{{{o},{n}}}' for o, n in nat) + '};',
     'inline constexpr Range kSet[] = {' + ','.join(f'{{{o},{n}}}' for o, n in sets) + '};',
     arr('kAxIdx', 'std::uint16_t', axidx),
     'inline constexpr Cond kCond[] = {' + ','.join('{%d,%d,%d,%d,%d,%d}' % c for c in conds) + '};',
     arr('kCondTot', 'std::int16_t', condtot),
     arr('kAxVals', 'std::int32_t', axvals),
     'inline constexpr Axis kAxis[kAxes] = {', *[f' {{"{k}",{kind},{base},{off},{n},{cap}}},' for k, kind, base, off, n, cap in ax_rows], '};',
     arr('kVal2', 'std::int16_t', val2, 30),
     'inline constexpr Line kLine[kLines] = {', *[f' {{"{f}",{c},{s},{b},{g},{ef},{nv},{im},{a},{d},{sl}}},' for f, c, s, b, g, ef, nv, im, a, d, sl in cpp_lines], '};',
     '// a 调律 value = lo + step x its step index (percent, levels, runes or N, as the catalog says)',
     'struct Range2 { std::uint32_t base; int lo, hi; };',
     'struct Tune { std::uint8_t engine, steps; float lo, step; };',
     f"inline constexpr unsigned kTunes = {len(r21['core']['tunings'])};",
     'inline constexpr Tune kTune[kTunes] = {' + ','.join('{%d,%d,%.4ff,%.4ff}' % (['大器晚成', '猎首', '登峰造极', '少年得志', '苦行', '如履薄冰', '一掷千金'].index(t['engine']), round((t['hi'] - t['lo']) / t['step']), t['lo'], t['step']) for t in r21['core']['tunings']) + '};',
     '// 核心遗物 engines: combined-multiplier rows (row = base + round(x*100) - lo, clamped) and the orb colour tuples',
     '// (ItemLotParam_enemy orb + (c0*9 + c1*3 + c2)*10, c: 0 blue 1 purple 2 gold)',
     *[f"inline constexpr Range2 kEng{k.capitalize()} = {{{v['base']}u,{v['lo']},{v['hi']}}};" for k, v in ENGINE.items() if k != 'orb'],
     f"inline constexpr std::uint32_t kOrbLot = {ENGINE['orb']['base']}u;",
     '// 大量消耗绝招量表时技艺恢复1次: HKS still puts this on when an ult goes off; Core only logs it and gives the charge from its own gauge watch',
     f"inline constexpr std::uint32_t kSkillChargeSentinel = {SKILL_SENTINEL}u;",
     "// 泡泡盾 (NF-bubble-shield): layer k = 振奋香药 bubble, gone when damaged and replaced by layer k-1; the mark row goes at a grace",
     "inline constexpr std::uint32_t kBubbleLayer[3] = {" + ", ".join(f"{x}u" for x in BUBBLE_LAYERS) + f"}}, kBubbleMark = {BUBBLE_MARK}u;",
     "inline constexpr std::uint8_t kBubbleCharges[7] = {" + ", ".join(str(x) for x in BUBBLE_CHARGES) + "};   // by grade",
     "// 使用魔法或祷告将辅助效果附加在自己身上时: with a root on (k copies -> root k), a new one of these buff rows -> payload 7037001",
     "inline constexpr std::uint32_t kSelfBuffRoot[] = {" + ", ".join(f"{x}u" for x in SELF_BUFF_ROOTS) + "};",
     "inline constexpr std::uint32_t kSelfBuffRow[] = {" + ", ".join(f"{x}u" for x, _, _ in SELF_BUFF_ROWS) + "};   // " + " / ".join(n for _, _, n in SELF_BUFF_ROWS),
     "inline constexpr std::uint32_t kSelfBuffPayload = 7037001u;",
     "// 使用圣杯瓶后，获得随机增益: trigger (625 listener, re-arms itself), rearm, marker (1 s, the drink landed);",
     "// buffs kFlaskBuff + (grade-1)*6 + kind, kinds 攻击力 / 恢复专注 (instant) / 持续回血 / 减伤率 / 持续恢复专注 / 强韧度",
     f"inline constexpr std::uint32_t kFlaskTrigger = {FLASK_TRIGGER}u, kFlaskRearm = {FLASK_REARM}u, kFlaskMark = {FLASK_MARK}u, kFlaskBuff = {FLASK_BASE}u;",
     "// 圣杯瓶援护 (Core puts these on per drink): bullet spawns - plain drink, slow drink (7010230 showed up), the allies'",
     "// copy of 圣杯瓶随机增益 kAidBuffSpawn + (grade-1)*6 + kind",
     f"inline constexpr std::uint32_t kAidSpawn = {AID_SPAWN}u, kAidSpawnSlow = {AID_SPAWN_SLOW}u, kAidBuffSpawn = {AID_BUFF_SPAWN}u, kSlowFlaskFlat = 7010230u;",
     "// 我方人物陷入濒死时: one stack row per downed teammate (Core puts on the first that is not on), once per teammate until a grace",
     "inline constexpr std::uint32_t kAllyDownRow[" + str(len(ALLY_ROWS)) + "] = {" + ", ".join(f"{x}u" for x in ALLY_ROWS) + "};",
     "// 商店 (gen/shop_ids.py): 刷新商品 / 轮盘券 goods and lineup rows (kFam order, 0 = none), their counters and the ESD handshake",
     f"inline constexpr std::uint32_t kShopRefreshGoods = {SHOP_REFRESH_GOODS}u, kShopCouponGoods = {SHOP_COUPON_GOODS}u, kShopCouponMark = {SHOP_COUPON_MARK}u;",
     "inline constexpr int kShopEntryRow[8] = {" + ", ".join(str(x) for x in SHOP_ENTRY_ROW) + "};",
     "inline constexpr int kShopCouponRow[8] = {" + ", ".join(str(x) for x in SHOP_COUPON_ROW) + "};",
     "inline constexpr int kShopWheelRow[8] = {" + ", ".join(str(x) for x in SHOP_WHEEL_ROW) + "};",   # 一掷千金
     "inline constexpr int kShopCouponCounter[3] = {" + ", ".join(str(x) for x in SHOP_COUPON_COUNTER) + f"}}, kShopEntryCounter = {SHOP_ENTRY_COUNTER};",
     f"inline constexpr int kShopFlagAsk = {SHOP_FLAG_ASK}, kShopFlagClosed = {SHOP_FLAG_CLOSED};",
     "// 油脂栏位: the rows Core rolls a grease into each batch (kFam order, 0 = none) and the greases",
     "inline constexpr int kShopGreaseRow[8][4] = {" + ", ".join("{" + ", ".join(str(x) for x in (r + [0] * 4)[:4]) + "}" for r in SHOP_GREASE_ROW) + "};",
     "inline constexpr std::uint32_t kShopGreaseGoods[] = {" + ", ".join(f"{x}u" for x in SHOP_GREASE_GOODS) + "};",
     "// the grace talk script raises it on every press of the grace button (esd/grace); Core clears it (RelicBuffs.inc Grace)",
     f"inline constexpr int kGraceFlag = {GRACE_FLAG};",
     "// 自身异常诅咒 (RelicCurse.inc): what Core puts on when the local player is poisoned / bleeding / asleep / mad",
     f"inline constexpr std::uint32_t kCursePoisonSpawn = {CURSE_ROW['poison_spawn']}u, kCurseBleedBuff = {CURSE_ROW['bleed_buff']}u, "
     f"kCurseSleepSpawn = {CURSE_ROW['sleep_spawn']}u, kCurseSleepRegen = {CURSE_ROW['sleep_regen']}u, kCurseHowl = {CURSE_ROW['howl']}u;",
     'struct OutRows { std::uint32_t base; int n; };   // 据点 A / B / D / E: row base + layer - 1',
     'inline constexpr OutRows kOutpost[4] = {' + ','.join(f'{{{b}u,{n}}}' for b, n in OUTPOST) + '};',
     '// 血量偏低时 减伤 (NF-7012200): one row per copy, multiplied; Core puts on kLowHpDrRow + k for k < copies (max kLowHpDrN)',
     f'inline constexpr std::uint32_t kLowHpDrRow = {LOWHP_DR}u; inline constexpr unsigned kLowHpDrN = 6;',
     *class_stam_cpp(),
     '// v74 强化射击 (NF-8340000): less damage falloff over distance, bowDistRate 30/40/50 - Core puts on kShootDistRow + (best grade - 1) / 2',
     f'inline constexpr std::uint32_t kShootDistRow = {SHOOT_DIST_ROW}u;',
     *stored_var_cpp(),
     '} // namespace relic_cat', '']
(OUT / 'RelicCatalog.generated.h').write_text('\n'.join(h), encoding='utf-8')

# ---------------------------------------------------------------- UI table (Abyss)
FMT = {'cooldown': '-%g%%', 'fpcost': '-%g%%', 'resist': '+%g', 'rain': '-%g%%', 'vig': '+%g', 'end': '+%g', 'mnd': '+%g'}   # points
FMT_LINE = {'NF-flask-charge': '+%g', 'NF-shop-more': '+%g', 'NF-shop-free-refresh': '%g 次', 'NF-levelup-regrant': '%g 分钟', 'NF-pickup-extra': '%g%%'}   # counts, not percents
def kind_of(e):
    ef = e['effect']
    if e['slot'] == 0: return 'Func'
    if e['budget'] == 1: return 'Atk'
    if e['budget'] == 2: return 'Cond'
    ax = ef.get('axis') or ''
    if ax.startswith('dr_'): return 'Dr'
    if ax == 'hp': return 'Hp'
    if ax in ('fp', 'st', 'flask'): return 'Res'
    if e['id'] in ('NF-three-shields-hp', 'NF-three-catalysts-fp') or ax in V61_AXES: return 'Stat'
    return 'Other'
def dir_of(e, kind):
    if kind in ('Atk', 'Cond'): return 0
    if kind == 'Dr': return 1
    if kind in ('Hp', 'Res', 'Stat'): return 2
    if (e['effect'].get('axis') or '') in ('cooldown', 'ult'): return 3
    return -1
def tag_of(e):
    ef = e['effect']
    if ef['type'] == 'axis': return AXES[ef['axis']]['label']
    if e['id'] == 'NF-three-shields-hp': return '生命力'
    if e['id'] == 'NF-three-catalysts-fp': return '集中力'
    return TAG.get(e['id'], '')
LABEL_FIX = {'[Weapon] Wraiths While Walking': '慢步移动时，召唤怨魂'}
def cstr(s): s = LABEL_FIX.get(s, s); return '"' + str(s).replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'
exec(open(HERE / 'line_desc.py', encoding='utf-8').read())
FMT_LINE.update(FMT_FIX)
def _stack_of(e):   # 重复装备: 0 不显示 1 不叠加 2 相加 3 叠加 4 同档不叠加、不同档相乘; cap (相加的上限)
    ef = e['effect']; t = ef['type']
    if t == 'axis': A = AXES[ef['axis']]; return (2, A['cap'] or 0) if A['kind'] == 'sum' else (3, 0)
    if t == 'axis_class':
        ax = next((x for v in ef['variants'] for x in v['axes'] if x in AXES), None)
        return ((2, AXES[ax]['cap'] or 0) if AXES[ax]['kind'] == 'sum' else (3, 0)) if ax else (0, 0)
    if t == 'cond':   # per copy 3 相乘, or 4 when the same tier counts once (对异常, as the game)
        if ef.get('perCopy'): return (4 if ef['perCopy']['tier'] else 3), 0
        return (2 if ef.get('totals') else 3 if ef['clones'] else 1), 0
    if t == 'native': return 1, 0
    if t == 'core': return (3 if ef['mech'] in ('hks370', 'hks369') else 0 if ef['mech'] == 'sortie2101' else 1), 0
    return 0, 0
def stack_of(e):   # a 特色 counts once, its best copy (Core Compute)
    if e['id'] == 'NF-7012200': return 5, 0   # its 减伤 multiplies per copy, the regen counts once
    if e['id'] == 'NF-7012300': return 6, 0   # only 减伤, per copy, multiplied (Core counts it with NF-7012200)
    s = _stack_of(e)
    return (1, 0) if e['slot'] == 0 and s[0] else s
labels = []; ui = []
for e in cat_lines:
    ef = e['effect']; vs = []
    if ef['type'] == 'native': vs = [v['label'] for v in ef['variants']] if len(ef['variants']) > 1 or '〈' in e['name'] else []
    elif ef['type'] == 'axis_class': vs = [v['label'] for v in ef['variants']] if len(ef['variants']) > 1 else []
    elif ef['type'] == 'core' and ef['mech'] == 'sortie2101':
        vs = [(VNAME.get(ae_of_sp(sp) or 0) or rowname(sp)) for _, sp in ef['variants']]
    off = len(labels); labels.extend(vs)
    kind = kind_of(e); fmt = 'nullptr'
    vals = e['values'] or []
    if vals: fmt = cstr(FMT_LINE.get(e['id']) or FMT.get(ef.get('axis', ''), '+%g' if e['id'] in THREE_STAT else '+%g%%'))
    v6 = [(vals[g] if g < len(vals) and vals[g] is not None else 0) for g in range(6)]
    st, cap = stack_of(e)
    ui.append((e['id'], e['name'], e['colour'], e['slot'], e['budget'], sum(1 << (g - 1) for g in e['grades']), len(vs), (2 if e.get('pool') is False else 1) if e['impl'] else 0,
               kind, dir_of(e, kind), tag_of(e), fmt, off, v6, DESC.get(e['id']), LABEL.get(e['id']), st, cap, e['slots'], ROW.get(e['id'])))
uidx = {u[0]: i for i, u in enumerate(ui)}
for f, *_ in EXTRA: assert f in uidx, f
for f in DESC: assert f in uidx, f
for f in ROW: assert f in uidx and ui[uidx[f]][3] == 0 and ui[uidx[f]][18] & 2, f
def cnull(s): return cstr(s) if s else 'nullptr'
tunes = r21['core']['tunings']
ENGINES = ['大器晚成', '猎首', '登峰造极', '少年得志', '苦行', '如履薄冰', '一掷千金']   # 如履薄冰 / 一掷千金 appended (saves store the number)
hu = ['#pragma once', '// Generated by gen/build_catalog.py from r21-lines.json (遗物大改). Do not edit.',
      'namespace relic_cat_ui {', 'enum class Kind : unsigned char { Func, Atk, Cond, Dr, Hp, Res, Stat, Other };',
      'struct Line { const char* fid; const char* name; unsigned char colour, slot, budget, grades, nvar, impl; Kind kind; signed char dir; const char* tag; const char* fmt; unsigned short varOff; float v[6];',
      '               const char* desc; const char* label; unsigned char stack; float cap; unsigned char slots; const char* row; };   // stack: 0 - 1 不叠加 2 相加 3 叠加 4 同档不叠加 5 仅减伤相乘 6 每件相乘; colour 4 = a number; row = short name of a 特色 shown in a number row',
      'inline constexpr const char* kVarLabel[] = {' + ''.join(cstr(x) + ',' for x in labels) + 'nullptr};',
      f'inline constexpr unsigned kLines = {len(ui)};',
      'inline constexpr Line kLine[kLines] = {',
      *[' {' + ','.join([cstr(f), cstr(n), str(c), str(s), str(b), str(g), str(nv), str(im), 'Kind::' + k, str(d), cstr(t), fm, str(o),
                         '{' + ','.join(f'{float(x)!r}f' for x in v6) + '}', cnull(de), cnull(lb), str(st), f'{float(cp)!r}f', str(sl), cnull(rw)]) + '},'
        for f, n, c, s, b, g, nv, im, k, d, t, fm, o, v6, de, lb, st, cp, sl, rw in ui],
      '};',
      'struct Extra { unsigned short line; const char* label; const char* fmt; float v[6]; };',
      f'inline constexpr unsigned kExtras = {len(EXTRA)};',
      'inline constexpr Extra kExtra[kExtras + 1] = {',
      *[' {' + ','.join([str(uidx[f]), cstr(lb), cstr(fm), '{' + ','.join(f'{float(x)!r}f' for x in v) + '}']) + '},' for f, lb, fm, v in EXTRA],
      ' {0,nullptr,nullptr,{}}};',
      'struct WeaponClass { const char* label; const char* members; };   // 〈武器大类〉 and the weapon types in it',
      f'inline constexpr unsigned kClasses = {len(CLASSES)};',
      'inline constexpr WeaponClass kClass[kClasses] = {' + ','.join('{' + cstr(c['label']) + ',' + cstr('、'.join(c['members'])) + '}' for c in CLASSES) + '};',
      'struct Tune { unsigned char engine; const char* text; float lo, hi, step; const char* unit; };',
      f'inline constexpr const char* kEngine[{len(ENGINES)}] = {{' + ','.join(cstr(x) for x in ENGINES) + '};',
      f'inline constexpr unsigned kTunes = {len(tunes)};',
      'inline constexpr Tune kTune[kTunes] = {',
      *[' {' + ','.join([str(ENGINES.index(t['engine'])), cstr(t['text']), f'{float(t["lo"])!r}f', f'{float(t["hi"])!r}f', f'{float(t["step"])!r}f', cstr(t['unit'])]) + '},' for t in tunes],
      '};', *stored_var_cpp(), '} // namespace relic_cat_ui', '']
# Display strings are keyed by the first C++ literal in each catalog record.
def apply_card_text(lines):
    import re, json
    patches = dict(json.loads((W / 'design/card_edits.json').read_text('utf-8')))
    pattern = re.compile(r'"(?:[^"\n\\]|\\.)*"')
    for row in lines:
        literals = list(pattern.finditer(row))
        if literals and literals[0][0] in patches:
            for slot, old, new in reversed(patches[literals[0][0]]):
                if slot < len(literals) and literals[slot][0] == old:
                    row = row[:literals[slot].start()] + new + row[literals[slot].end():]
        yield row
(OUT / 'relic_catalog.generated.h').write_text('\n'.join(apply_card_text('\n'.join(hu).split('\n'))), encoding='utf-8')
print('cpp', len(ids), 'ids', len(nat), 'nat', len(sets), 'sets', len(conds), 'conds', 'labels', len(labels))


def _vals(fm, v6, extra):
    if fm == 'nullptr' or not any(v6): return ''
    f = fm.strip('"')
    def one(x): return f.replace('%g', f'{x:g}').replace('%%', '%')
    xs = [one(x) if x else '—' for x in v6]
    s = xs[0] if len(set(xs)) == 1 else ' / '.join(xs)
    for lb, f2, vv in extra:
        ys = [f2.replace('%g', f'{x:g}').replace('%%', '%') if x else '—' for x in vv]
        s += f'；{lb} ' + (ys[-1] if len(set(ys)) == 1 else ' / '.join(ys))
    return s
_COL = ['红', '蓝', '黄', '绿']
_KIND = [('Atk', '攻击力（常驻）'), ('Cond', '攻击力（有条件）'), ('Dr', '减伤率'), ('Hp', '血量'), ('Res', '专注值／精力／圣杯瓶'), ('Stat', '能力值'), ('Other', '其他')]
_ext = {}
for f, lb, fm, v in EXTRA: _ext.setdefault(f, []).append((lb, fm, v))
def _row(u):
    f, n, c, s, b, g, nv, im, k, d, t, fm, o, v6, de, lb, st, cp, sl, rw = u
    name = n + (f'（{nv} 种）' if nv else '')
    both = ('　特色／数值都可' + (f'（数值行：{rw}）' if rw else '')) if sl == 3 else ''
    desc = (de or '').replace('\n', ' ')
    return f'| {name}{both} | {_vals(fm, v6, _ext.get(f, []))} | {desc} |'
_md = ['# 遗物词条池', '', f'生成：gen/build_catalog.py（{len(ui)} 条词条）。数值格写 I / II / III / IV / V / VI，各品阶相同只写一次。', '']
for title, im_want in (('进池（会抽到）', 1), ('不进池（已有的遗物照样生效）', 2)):
    sel = [u for u in ui if u[7] == im_want]
    _md += [f'## {title}：{len(sel)} 条', '']
    for ci, cn in enumerate(_COL):
        rows = [u for u in sel if u[3] == 0 and u[2] == ci]
        if not rows: continue
        _md += [f'### 特色·{cn}：{len(rows)} 条', '', '| 词条 | 数值 | 说明 |', '|---|---|---|', *[_row(u) for u in rows], '']
    for kk, kn in _KIND:
        rows = [u for u in sel if u[3] == 1 and u[8] == kk]
        if not rows: continue
        _md += [f'### 数值·{kn}：{len(rows)} 条', '', '| 词条 | 数值 | 说明 |', '|---|---|---|', *[_row(u) for u in rows], '']
(OUT / 'pool-list.md').write_text('\n'.join(_md), encoding='utf-8')
