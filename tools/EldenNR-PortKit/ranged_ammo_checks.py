"""NR player ammo routing and bullet layout for ported bows/crossbows.

arrow-offset-range: NR resolves player shots through BehaviorParam_PC variation
hero-ammo-base + SpEffectParam.arrowBehaviorOffset. Native offsets stop at 31;
ports that used 32 (greases) and 40-42 (ERR DLC ranged) fired vanilla ammo in
game, so a changed SpEffect with an offset above the native maximum fails.

bullet-nr-layout: NR reuses the bytes PARAMDEF still names *DamageDamp /
staminaDamp / knockbackDamp (player arrows: u16 420 + float 0.02). A new or
changed Bullet fired from a player ammo family (variation 5000-5399) must carry
a byte pattern that native rows of the same family use; ER damp values copied
there are not NR data.

ammo-hit-sfx-hidden: NR ballista / greatbow bolts carry isDisableHitSfx_byChrAndObj 1
(their own hit SFX is not shown on bodies). A ported ammo bullet cloned from such a
template that brings a foreign hit SFX (ERR DLC Rabbath's Greatbolt explosion
5350002) kept the flag, so the shot stopped on enemies without exploding in game
(ERR DLC ranged). New or changed explosive bullets (HitBulletID set) of a player
ammo family whose hit SFX is not a native hit SFX of that family must not hide it on
bodies. Plain shots are left alone: ERR itself hides some art-shot hit SFX.

behavior-judge-raw-id: a 4-digit TAE judge 3xxx / 6xxx / 9xxx is looked up as
T + variation*1000 + xxx, then T + xxx (T = 3e8 / 6e8 / 9e8). A new row at the raw
ID (ERR's common behaviour 3120 copied as BehaviorParam_PC:3120) is never read; NR
fired native 300000120 instead and the Igon art roar never appeared (ERR DLC ranged).

bullet-damp-stuck: the four bytes fireDamageDamp..knockbackDamp of any Bullet are one float32 in NR (its own rows
0 / -1.0, arrows 0.02). ER/ERR's 100 in all four is 1.7e22 and the bullet stays where it spawned: 流纹大槌's hammer
(melee-a ) and the 9-06 Smithscript spear. A new or changed Bullet whose float is huge or not finite fails.

bullet-atk-speffect-dead: a bullet hit builds its hit SpEffect list from Bullet.spEffectId0-4 only
(nightreign.exe 0x140538970 / 0x140E87790; the AtkParam list 0x140E70030 is for non-bullet attacks), so an
AtkParam_Pc spEffectId that only bullets reference never applies. An ERR ranged port placed the successive-hit
marker 6902 on 89 native ammo AtkParam rows for 雪魔女的盟誓; NR's own 6902 on arrow
AtkParam 20000000 / 5100300 is equally dead. A changed existing AtkParam row whose new spEffectId values are reached
only through Bullet.atkId_Bullet fails; put them in the bullet's spEffectId slots.
"""
from collections import defaultdict

DAMP = ['damageDamp', 'spelDamageDamp', 'fireDamageDamp', 'thunderDamageDamp', 'staminaDamp', 'knockbackDamp']
AMMO = range(5000, 5400)


def _rows(reg, param, fields):
    return {r['id']: r['cells'] for r in reg.column(param, fields)}


def offset_issues(cand, base):
    before = _rows(base, 'SpEffectParam', ['arrowBehaviorOffset'])
    native_max = max((v['arrowBehaviorOffset'] for v in before.values()), default=31)
    out = []
    for rid, v in sorted(_rows(cand, 'SpEffectParam', ['arrowBehaviorOffset']).items()):
        off = v['arrowBehaviorOffset']
        if off > native_max and before.get(rid) != v:
            out.append(dict(level='FAIL', check='arrow-offset-range', object=f'SpEffectParam:{rid}.arrowBehaviorOffset',
                            message=f'箭矢路由偏移 {off} 超出 NR 原生最大 {native_max}，实机仍射原版箭；改用 ≤{native_max} 的偏移',
                            offset=off, nativeMaximum=native_max))
    return out


def layout_issues(cand, base):
    fields = ['variationId', 'refType', 'refId']
    cb, bb = _rows(cand, 'BehaviorParam_PC', fields), _rows(base, 'BehaviorParam_PC', fields)
    cbul, bbul = _rows(cand, 'Bullet', DAMP), _rows(base, 'Bullet', DAMP)
    native = defaultdict(set)
    for v in bb.values():
        if v['refType'] == 1 and v['variationId'] in AMMO and v['refId'] in bbul:
            native[v['variationId'] // 100].add(tuple(bbul[v['refId']][f] for f in DAMP))
    out, seen = [], set()
    for rid, v in sorted(cb.items()):
        bid = v['refId']
        if v['refType'] != 1 or v['variationId'] not in AMMO or bid not in cbul or bid in seen:
            continue
        if bbul.get(bid) == cbul[bid]:
            continue
        seen.add(bid)
        fam = v['variationId'] // 100
        got = tuple(cbul[bid][f] for f in DAMP)
        if native[fam] and got not in native[fam]:
            out.append(dict(level='FAIL', check='bullet-nr-layout', object=f'Bullet:{bid}',
                            message=f'玩家弹药族 {fam}xx 的子弹 damp 字节 {list(got)} 不是 NR 原生布局（NR 在这里存 u16＋float），'
                                    '沿用同族 NR 模板子弹的这几个字段',
                            behavior=f'BehaviorParam_PC:{rid}', bytes=list(got)))
    return out


def hit_sfx_issues(cand, base):
    fields = ['variationId', 'refType', 'refId']
    sf = ['sfxId_Hit', 'isDisableHitSfx_byChrAndObj', 'HitBulletID']
    cb, bb = _rows(cand, 'BehaviorParam_PC', fields), _rows(base, 'BehaviorParam_PC', fields)
    cbul, bbul = _rows(cand, 'Bullet', sf), _rows(base, 'Bullet', sf)
    native = defaultdict(set)
    for v in bb.values():
        if v['refType'] == 1 and v['variationId'] in AMMO and v['refId'] in bbul:
            native[v['variationId'] // 100].add(bbul[v['refId']]['sfxId_Hit'])
    out, seen = [], set()
    for rid, v in sorted(cb.items()):
        bid = v['refId']
        if v['refType'] != 1 or v['variationId'] not in AMMO or bid not in cbul or bid in seen:
            continue
        seen.add(bid)
        b = cbul[bid]
        if bbul.get(bid) == b or b['isDisableHitSfx_byChrAndObj'] != 1 or b['sfxId_Hit'] <= 0 or b['HitBulletID'] <= 0:
            continue
        fam = v['variationId'] // 100
        if native[fam] and b['sfxId_Hit'] not in native[fam]:
            out.append(dict(level='FAIL', check='ammo-hit-sfx-hidden', object=f'Bullet:{bid}.isDisableHitSfx_byChrAndObj',
                            message=f'移植弹药的命中特效 {b["sfxId_Hit"]} 不是 {fam}xx 族原生特效，却沿用了模板的'
                                    'isDisableHitSfx_byChrAndObj=1，打中敌人时特效（如爆炸）不显示；按来源子弹改为 0',
                            behavior=f'BehaviorParam_PC:{rid}', sfxHit=b['sfxId_Hit']))
    return out


def raw_judge_issues(cand, base):
    before = _rows(base, 'BehaviorParam_PC', ['refId'])
    out = []
    for rid in sorted(_rows(cand, 'BehaviorParam_PC', ['refId'])):
        if 1000 <= rid < 10000 and rid // 1000 in (3, 6, 9) and rid not in before:
            t = rid // 1000 * 100000000
            out.append(dict(level='FAIL', check='behavior-judge-raw-id', object=f'BehaviorParam_PC:{rid}',
                            message=f'TAE 判定 {rid} 在 NR 查 {t}＋变体×1000＋{rid % 1000}，再查 {t + rid % 1000}，'
                                    f'不会读原始行号 {rid}；改用 {t // 100000000}xxx 表里的空号并同步改 TAE 判定',
                            lookup=t + rid % 1000))
    return out


ATK_SP = [f'spEffectId{k}' for k in range(5)]


def bullet_atk_speffect_issues(cand, base):
    before = _rows(base, 'AtkParam_Pc', ATK_SP)
    direct = {v['refId'] for v in _rows(cand, 'BehaviorParam_PC', ['refType', 'refId']).values() if v['refType'] == 0}
    by_bullet = defaultdict(list)
    for bid, v in _rows(cand, 'Bullet', ['atkId_Bullet']).items():
        if v['atkId_Bullet'] > 0:
            by_bullet[v['atkId_Bullet']].append(bid)
    out = []
    for rid, v in sorted(_rows(cand, 'AtkParam_Pc', ATK_SP).items()):
        old = before.get(rid)
        if old is None or rid in direct or rid not in by_bullet:
            continue
        added = sorted({v[k] for k in ATK_SP if v[k] > 0} - {old[k] for k in ATK_SP if old[k] > 0})
        if added:
            out.append(dict(level='FAIL', check='bullet-atk-speffect-dead', object=f'AtkParam_Pc:{rid}',
                            message=f'新加的命中 SpEffect {added} 写在 AtkParam 上，但这行只由子弹引用；子弹命中只读 '
                                    f'Bullet.spEffectId0-4，不读 AtkParam，实机不生效。改写到子弹（如 Bullet:{by_bullet[rid][0]}）的空槽',
                            speffects=added, bullets=by_bullet[rid][:5]))
    return out


def damp_float(cells):
    import math
    import struct
    f = struct.unpack('<f', struct.pack('<4b', *(cells[k] for k in DAMP[2:])))[0]
    return f if math.isfinite(f) else float('inf')


def stuck_issues(cand, base):
    before = _rows(base, 'Bullet', DAMP)
    out = []
    for rid, v in sorted(_rows(cand, 'Bullet', DAMP).items()):
        if before.get(rid) != v and abs(damp_float(v)) > 1e3:
            out.append(dict(level='FAIL', check='bullet-damp-stuck', object=f'Bullet:{rid}',
                            message=f'子弹 damp 字节 {[v[k] for k in DAMP]} 在 NR 里读成 float {damp_float(v):.3g}，子弹会停在原地；'
                                    '写 NR 默认 0,0,0,0,-128,-65（玩家弹药用同族原生布局）',
                            bytes=[v[k] for k in DAMP]))
    return out


def check(cand, base, report):
    if base is None:
        return
    for it in (offset_issues(cand, base) + layout_issues(cand, base) + hit_sfx_issues(cand, base)
               + raw_judge_issues(cand, base) + bullet_atk_speffect_issues(cand, base) + stuck_issues(cand, base)):
        extra = {k: v for k, v in it.items() if k not in ('level', 'check', 'object', 'message')}
        report.add(it['level'], it['check'], it['object'], it['message'], **extra)
