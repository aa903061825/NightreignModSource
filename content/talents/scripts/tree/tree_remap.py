"""Map saved builds to the current layout by hero, name and occurrence. Read prior layout headers from data and write out/yongye_tree_prev.h."""
import re
from pathlib import Path

W = Path(__file__).resolve().parent.parent.parent
NEW = W / 'out/yongye_tree.h'
OUT = W / 'out/yongye_tree_prev.h'
PREV_VERSION, PREV = 46, W / 'data/yongye_tree.t46-shipped.h'   # 2.8.1 stable
LAST_VERSION, LAST = 51, W / 'data/yongye_tree.t51-shipped.h'   # 2.8.2 beta1
RENAMED = {}     # (hero, name now): name then
RESET = set()    # names whose saved picks mean something else now (option indexes moved)
DEF = re.compile(r'^\s*\{"((?:[^"\\]|\\.)*)", "((?:[^"\\]|\\.)*)", "((?:[^"\\]|\\.)*)", "(\w*)", (-?\d+), (-?\d+), ([\w| ]+), "?(\w*)"?')


def defs(path):
    text = path.read_bytes().decode('utf-8').replace('\r\n', '\n')
    body = text[text.index('inline constexpr Def kDefs[kSlotTotal] = {'):]
    body = body[:body.index('}};') + 2]
    rows = [m for m in (DEF.match(ln) for ln in body.splitlines()[1:]) if m]
    hero_from = [int(x) for x in re.search(r'kHeroFrom\[kHeroCount \+ 1\] = \{([^}]*)\}', text).group(1).split(',')]
    total = int(re.search(r'kSlotTotal = (\d+)', text).group(1))
    assert len(rows) == total, (path.name, len(rows), total)
    return [dict(i=i, hero=max(k for k in range(len(hero_from) - 1) if hero_from[k] <= i), name=m.group(1), cost=int(m.group(5)))
            for i, m in enumerate(rows)], total


def keyed(ds):
    seen, out = {}, {}
    for d in ds:
        k = (d['hero'], d['name'])
        seen[k] = seen.get(k, 0) + 1
        out[k + (seen[k],)] = d['i']
    return out


new, n_new = defs(NEW)
new_by = keyed(new)


def remap(path, version):
    old, n_old = defs(path)
    old_by = keyed(old)
    m = [-1] * n_new
    for k, i in new_by.items():
        m[i] = -1 if k[1] in RESET else old_by.get((k[0], RENAMED.get(k[:2], k[1]), k[2]), -1)
    cost = {d['i']: d['cost'] for d in old}
    up = [i for i in range(n_new) if m[i] >= 0 and new[i]['cost'] > cost[m[i]]]
    got = {m[i] for i in range(n_new) if m[i] >= 0}
    print(f'tree {version}: {n_old} -> {n_new} slots, kept {len(got)}, cost up {[new[i]["name"] for i in up]}')
    print('  new ', [(new[i]['hero'], new[i]['name']) for i in range(n_new) if m[i] < 0])
    print('  gone', [(d['hero'], d['name']) for d in old if d['i'] not in got])
    return m, n_old, up or [-1]


prev, n_prev, prev_up = remap(PREV, PREV_VERSION)
last, n_last, last_up = remap(LAST, LAST_VERSION)
r52, n52, up52 = remap(W / 'data/yongye_tree.t52-shipped.h',52)
r53,n53,up53=remap(W / 'data/yongye_tree.t53-shipped.h',53)
r54,n54,up54=remap(W / 'data/yongye_tree.t54-shipped.h',54)
r55,n55,up55=remap(W / 'data/yongye_tree.t55-shipped.h',55)
r56,n56,up56=remap(W / 'data/yongye_tree.t56-shipped.h',56)
r72,n72,up72=remap(W / 'data/yongye_tree.t72-shipped.h',72)
r71,n71,up71=remap(W / 'data/yongye_tree.t71-shipped.h',71)
r70,n70,up70=remap(W / 'data/yongye_tree.t70-shipped.h',70)
r69,n69,up69=remap(W / 'data/yongye_tree.t69-shipped.h',69)
r68,n68,up68=remap(W / 'data/yongye_tree.t68-shipped.h',68)
r67,n67,up67=remap(W / 'data/yongye_tree.t67-shipped.h',67)
r66,n66,up66=remap(W / 'data/yongye_tree.t66-shipped.h',66)
r65,n65,up65=remap(W / 'data/yongye_tree.t65-shipped.h',65)
r64,n64,up64=remap(W / 'data/yongye_tree.t64-shipped.h',64)
r63,n63,up63=remap(W / 'data/yongye_tree.t63-shipped.h',63)
r62,n62,up62=remap(W / 'data/yongye_tree.t62-shipped.h',62)
r61,n61,up61=remap(W / 'data/yongye_tree.t61-shipped.h',61)
r60,n60,up60=remap(W / 'data/yongye_tree.t60-shipped.h',60)
r59,n59,up59=remap(W / 'data/yongye_tree.t59-shipped.h',59)
r58,n58,up58=remap(W / 'data/yongye_tree.t58-shipped.h',58)
r57,n57,up57=remap(W / 'data/yongye_tree.t57-shipped.h',57)
kept=lambda v: [d['i'] for d in defs(W / f'data/yongye_tree.t{v}-shipped.h')[0] if d['name'] not in ('潜在能力卡池', '大狗嚼嚼嚼', '踢墙跳跃')]
assert n72==n_new and up72==[-1] and r72==list(range(n_new))   # same nodes, one option less
assert n_new==419 and n71==420 and up71==[-1] and [i for i in r71 if i>=0]==kept(71) and [new[i]['name'] for i in range(n_new) if r71[i]<0]==['潜在能力倾向']*10
assert n70==421 and up70==[-1] and [i for i in r70 if i>=0]==kept(70) and [new[i]['name'] for i in range(n_new) if r70[i]<0]==['潜在能力倾向']*10
assert n69==420 and up69==[-1] and [i for i in r69 if i>=0]==kept(69) and sorted(new[i]['name'] for i in range(n_new) if r69[i]<0)==sorted([])
assert n68==419 and up68==[-1] and [i for i in r68 if i>=0]==kept(68) and sorted(new[i]['name'] for i in range(n_new) if r68[i]<0)==sorted(['深渊投掷'])
assert n67==418 and up67==[-1] and [i for i in r67 if i>=0]==kept(67) and sorted(new[i]['name'] for i in range(n_new) if r67[i]<0)==sorted(['伏狼']+['深渊投掷'])
assert n66==417 and up66==[-1] and [i for i in r66 if i>=0]==kept(66) and sorted(new[i]['name'] for i in range(n_new) if r66[i]<0)==sorted(['亡魂一刺']+['伏狼']+['深渊投掷'])
assert n65==415 and up65==[-1] and [i for i in r65 if i>=0]==kept(65) and sorted(new[i]['name'] for i in range(n_new) if r65[i]<0)==sorted(['镜返', '止水']+['亡魂一刺']+['伏狼']+['深渊投掷'])
assert n64==413 and up64==[-1] and [i for i in r64 if i>=0]==kept(64) and sorted(new[i]['name'] for i in range(n_new) if r64[i]<0)==sorted(['狼袭', '连翻重斩']+['镜返', '止水']+['亡魂一刺']+['伏狼']+['深渊投掷'])
assert n63==412 and up63==[-1] and [i for i in r63 if i>=0]==kept(63) and sorted(new[i]['name'] for i in range(n_new) if r63[i]<0)==sorted(['凌空猎击']+['狼袭', '连翻重斩']+['镜返', '止水']+['亡魂一刺']+['伏狼']+['深渊投掷'])
assert n62==411 and up62==[-1] and [i for i in r62 if i>=0]==kept(62) and sorted(new[i]['name'] for i in range(n_new) if r62[i]<0)==sorted(['王狼合体']+['凌空猎击']+['狼袭', '连翻重斩']+['镜返', '止水']+['亡魂一刺']+['伏狼']+['深渊投掷'])
assert n61==410 and up61==[-1] and [i for i in r61 if i>=0]==kept(61) and sorted(new[i]['name'] for i in range(n_new) if r61[i]<0)==sorted(['八方无隙']+['王狼合体']+['凌空猎击']+['狼袭', '连翻重斩']+['镜返', '止水']+['亡魂一刺']+['伏狼']+['深渊投掷'])
assert n60==407 and up60==[-1] and [i for i in r60 if i>=0]==kept(60) and sorted(new[i]['name'] for i in range(n_new) if r60[i]<0)==sorted(['兽背庇护', '兽口衔剑', '坚韧兽躯']+['八方无隙']+['王狼合体']+['凌空猎击']+['狼袭', '连翻重斩']+['镜返', '止水']+['亡魂一刺']+['伏狼']+['深渊投掷'])
assert n59==397 and up59==[-1] and [i for i in r59 if i>=0]==kept(59) and sorted(new[i]['name'] for i in range(n_new) if r59[i]<0)==sorted(['潜在能力倾向']*10+['兽背庇护', '兽口衔剑', '坚韧兽躯']+['八方无隙']+['王狼合体']+['凌空猎击']+['狼袭', '连翻重斩']+['镜返', '止水']+['亡魂一刺']+['伏狼']+['深渊投掷'])
assert n58==393 and up58==[-1] and [i for i in r58 if i>=0]==kept(58)
assert n57==392 and up57==[-1] and [i for i in r57 if i>=0]==kept(57)
assert n56==390 and up56==[-1] and [i for i in r56 if i>=0]==list(range(n56))
assert n55==388 and up55==[-1] and [i for i in r55 if i>=0]==list(range(n55))
assert n54==387 and up54==[-1] and [i for i in r54 if i>=0]==list(range(n54))
assert n53==384 and n52==383 and up53==up52==[-1]
assert [j for j in r53 if j>=0]==list(range(n53)) and [j for j in r52 if j>=0]==list(range(n52))
row = lambda xs: ", ".join(map(str, xs))
hdr = ('// Generated by scripts/tree/tree_remap.py: saves of the layouts still out there, each node\'s points moved to its slot now\n'
       '// (matched by hero + name); new nodes start empty, cut nodes give their points back.\n'
       '#pragma once\n#include <cstdint>\nnamespace yongye {\n'
       f'// 2.8.1 stable: kFromPrev[new slot] = the tree-{PREV_VERSION} slot (-1 = starts empty)\n'
       f'inline constexpr int kPrevTreeVersion = {PREV_VERSION}, kPrevSlotTotal = {n_prev};\n'
       f'inline constexpr int16_t kFromPrev[{n_new}] = {{{row(prev)}}};\n'
       f'// slots that cost more than on tree {PREV_VERSION}: a build the cost puts over the level gives these back (FromPrev); -1 = none\n'
       f'inline constexpr int16_t kCostUp[{len(prev_up)}] = {{{row(prev_up)}}};\n'
       f'// 2.8.2 beta1: kFromLast[new slot] = the tree-{LAST_VERSION} slot (-1 = starts empty)\n'
       f'inline constexpr int kLastTreeVersion = {LAST_VERSION}, kLastSlotTotal = {n_last};\n'
       f'inline constexpr int16_t kFromLast[{n_new}] = {{{row(last)}}};\n'
       f'// slots that cost more than on tree {LAST_VERSION}; -1 = none\n'
       f'inline constexpr int16_t kLastCostUp[{len(last_up)}] = {{{row(last_up)}}};\n'
       f'inline constexpr int kTree52 = 52, kSlots52 = {n52};\n'
       f'inline constexpr int16_t kFrom52[{n_new}] = {{{row(r52)}}};\n}}  // namespace yongye\n')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree53 = 53, kSlots53 = {n53};\ninline constexpr int16_t kFrom53[{n_new}] = {{{row(r53)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree54 = 54, kSlots54 = {n54};\ninline constexpr int16_t kFrom54[{n_new}] = {{{row(r54)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree55 = 55, kSlots55 = {n55};\ninline constexpr int16_t kFrom55[{n_new}] = {{{row(r55)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree56 = 56, kSlots56 = {n56};\ninline constexpr int16_t kFrom56[{n_new}] = {{{row(r56)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree57 = 57, kSlots57 = {n57};\ninline constexpr int16_t kFrom57[{n_new}] = {{{row(r57)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree58 = 58, kSlots58 = {n58};\ninline constexpr int16_t kFrom58[{n_new}] = {{{row(r58)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree59 = 59, kSlots59 = {n59};\ninline constexpr int16_t kFrom59[{n_new}] = {{{row(r59)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree60 = 60, kSlots60 = {n60};\ninline constexpr int16_t kFrom60[{n_new}] = {{{row(r60)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree61 = 61, kSlots61 = {n61};\ninline constexpr int16_t kFrom61[{n_new}] = {{{row(r61)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree62 = 62, kSlots62 = {n62};\ninline constexpr int16_t kFrom62[{n_new}] = {{{row(r62)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree63 = 63, kSlots63 = {n63};\ninline constexpr int16_t kFrom63[{n_new}] = {{{row(r63)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree64 = 64, kSlots64 = {n64};\ninline constexpr int16_t kFrom64[{n_new}] = {{{row(r64)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree65 = 65, kSlots65 = {n65};\ninline constexpr int16_t kFrom65[{n_new}] = {{{row(r65)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree66 = 66, kSlots66 = {n66};\ninline constexpr int16_t kFrom66[{n_new}] = {{{row(r66)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree67 = 67, kSlots67 = {n67};\ninline constexpr int16_t kFrom67[{n_new}] = {{{row(r67)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree68 = 68, kSlots68 = {n68};\ninline constexpr int16_t kFrom68[{n_new}] = {{{row(r68)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree69 = 69, kSlots69 = {n69};\ninline constexpr int16_t kFrom69[{n_new}] = {{{row(r69)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree70 = 70, kSlots70 = {n70};\ninline constexpr int16_t kFrom70[{n_new}] = {{{row(r70)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree71 = 71, kSlots71 = {n71};\ninline constexpr int16_t kFrom71[{n_new}] = {{{row(r71)}}};\n}}  // namespace yongye')
hdr=hdr.replace('}  // namespace yongye',f'inline constexpr int kTree72 = 72, kSlots72 = {n72};\ninline constexpr int16_t kFrom72[{n_new}] = {{{row(r72)}}};\n}}  // namespace yongye')
OUT.write_bytes(hdr.encode('utf-8'))
