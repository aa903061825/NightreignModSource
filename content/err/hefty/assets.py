"""Hefty pots: Chinese/English goods text (FMG_ROWS), item icons (private atlas, ICON_IMPORT) and knowledge images.

Text follows NR's own small pots: ER wording minus the crafting line ("使用大龟裂壶制作的其中一项道具。");
the ERR-only holy/sleep pots are written from NR's small holy/sleep text (no FP, no ERR icon lines). Every caption
ends with the scholar line of the integrated pots (L2 growth, mastery effect).
Writes hefty/assets/{text-ops,icon-ops}.json and icons/knowledge/knowledge-members.json.
"""
import json, re, sys
from pathlib import Path

W = Path(__file__).resolve().parent.parent
H = W / 'hefty'
A = H / 'assets'
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit/weaponport"))
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit"))
import core, text as wt, port_gates as pg
from knowledge_icons import effective_asset

ROOT = W / 'inputs/base'
POOL = 16400000
ERR_ONLY = {2000350, 2000640}


class Shim:
    """The parts of weaponport's Batch the text helpers use."""
    def __init__(self):
        self.work, self.cfg = A, {}

    def run(self, args, label, check=True):
        return core.Batch.run(self, args, label, check)

    def effective(self, rel):
        return ROOT / rel if (ROOT / rel).is_file() else None


b = Shim()
A.mkdir(exist_ok=True)


def fmg(path):
    d = json.load(open(path, encoding='utf-8'))
    out, members = {}, {}
    for m in d['Members']:
        c = wt.canon(m['MemberName'].split('\\')[-1])
        members.setdefault(c, m)
        for r in m.get('Rows', []):
            if r.get('Text') and r.get('Occurrence', 0) == 0:
                out.setdefault(c, {}).setdefault(r['RowId'], r['Text'])
    return out, members


design = json.load(open(H / 'design.json', encoding='utf-8'))
goods = [int(g) for g in design]
text = {}
for lang in ('zh', 'en'):
    er, _ = fmg(W / f'text/er-{lang}.json')
    err, _ = fmg(W / f'text/err-{lang}.json')
    nr, _ = fmg(W / f'text/base-{lang}.json')
    t = text[lang] = {}
    for g in goods:
        if g in ERR_ONLY:
            continue
        name, info, cap = er['GoodsName'][g], er['GoodsInfo'][g], er['GoodsCaption'][g]
        cap = re.sub(r'^(使用大龟裂壶制作的其中一项道具。|Craftable item prepared using a hefty cracked pot\.)\n', '', cap)
        cap = re.sub(r'^A cocktail of (.+?) is sealed inside\.', r'A cocktail of \1 sealed inside a hefty pot.', cap)
        assert '龟裂壶' not in cap and 'Craftable' not in cap and '专注值' not in cap + info and 'FP' not in cap + info, (g, cap)
        t[g] = dict(GoodsName=name, GoodsInfo=info, GoodsCaption=cap)
    zh = lang == 'zh'
    # ERR-only: NR's own small-pot text, as a hefty pot
    t[2000350] = dict(
        GoodsName=err['GoodsName'][2000350],
        GoodsInfo='能丢向敌人，给予更大幅圣属性伤害' if zh else 'Throw at enemies to inflict severe holy damage',
        GoodsCaption=nr['GoodsCaption'][350].replace('祷告的壶。', '祷告的大壶。').replace('给予圣属性伤害', '给予更大幅圣属性伤害')
        .replace('被圣水壶', '被大圣水壶') if zh else
        nr['GoodsCaption'][350].replace('Enchanted by', 'A hefty pot enchanted by').replace('inflict holy damage', 'inflict severe holy damage'))
    t[2000640] = dict(
        GoodsName=err['GoodsName'][2000640],
        GoodsInfo='能丢向敌人，大幅累积催眠量表' if zh else 'Throw at enemies to cause a large buildup of sleep',
        GoodsCaption=nr['GoodsCaption'][640].replace('祷告的壶。', '祷告的大壶。').replace('累积催眠量表', '大幅累积催眠量表') if zh else
        nr['GoodsCaption'][640].replace('Pot enchanted by', 'A hefty pot enchanted by').replace('cause buildup of sleep', 'cause a large buildup of sleep'))
    for g in ERR_ONLY:
        c = t[g]['GoodsCaption']
        assert ('大壶' in c if zh else 'hefty pot' in c) and ('更大幅' in c or '大幅' in c if zh else 'severe' in c or 'large' in c), (g, c)

# scholar line, worded like the integrated pots (620 / 661 / 2000650)
SCHOLAR = {
    2000300: ('火属性伤害随之增强。', '壶破裂后还会向四周溅出火焰。', 'Higher proficiency increases fire damage. At mastery, the shattered pot also scatters flames.'),
    2000310: ('伤害与削韧能力随之增强。', '壶破裂后还会向四周迸射碎石。', 'Higher proficiency increases damage and poise damage. At mastery, the shattered pot also scatters rock shards.'),
    2000320: ('雷属性伤害随之增强。', '还会追加落雷。', 'Higher proficiency increases lightning damage. At mastery, lightning also strikes from above.'),
    2000330: ('剧毒累积随之增强。', '被命中的敌人一段时间内受到的异常状态伤害提高。', 'Higher proficiency increases deadly poison buildup. At mastery, struck foes take more damage from status ailments for a time.'),
    2000340: ('出血累积随之增强。', '壶破裂后还会向四周放出更多血蝇。', 'Higher proficiency increases blood loss buildup. At mastery, the shattered pot releases more swarms all around.'),
    2000350: ('圣属性伤害随之增强。', '还会恢复周围同伴的HP。', 'Higher proficiency increases holy damage. At mastery, it also restores HP to nearby allies.'),
    2000360: ('冻伤累积随之增强。', '壶破裂后还会留下一片冰霜。', 'Higher proficiency increases frostbite buildup. At mastery, the shattered pot also leaves a field of frost.'),
    2000370: ('中毒累积随之增强。', '被命中的敌人一段时间内异常抗性降低。', 'Higher proficiency increases poison buildup. At mastery, struck foes have lowered status resistance for a time.'),
    2000380: ('命中伤害随之增强。', '壶破裂后还会向四周溅出油污。', 'Higher proficiency increases impact damage. At mastery, the shattered pot also splashes oil all around.'),
    2000600: ('伤害随之增强。', '壶破裂后还会向四周溅出火焰。', 'Higher proficiency increases damage. At mastery, the shattered pot also scatters flames.'),
    2000620: ('癫火伤害随之增强。', '壶破裂后还会向四周溅出癫火。', 'Higher proficiency increases frenzied flame damage. At mastery, the shattered pot also scatters frenzied flames.'),
    2000640: ('催眠累积随之增强。', '还会留下恢复同伴专注值的雾气。', "Higher proficiency increases sleep buildup. At mastery, it also leaves a mist that restores allies' FP."),
    2000660: ('魔力伤害随之增强。', '壶破裂后还会释放追踪魔力弹。', 'Higher proficiency increases magic damage. At mastery, the shattered pot also releases homing projectiles.'),
    2000670: ('猩红腐败累积随之增强。', '还会累积中毒量表。', 'Higher proficiency increases scarlet rot buildup. At mastery, it also builds up poison.'),
    2000690: ('雷属性伤害随之增强。', '四周还会落下蔓延的红雷。', 'Higher proficiency increases lightning damage. At mastery, spreading red lightning also strikes all around.'),
}
assert set(SCHOLAR) == set(goods)
for lang, t in text.items():
    for g in goods:
        grow, mastery, en_line = SCHOLAR[g]
        line = f'学者提升壶类熟练度后，{grow}\n精通时，{mastery}' if lang == 'zh' else 'Scholar proficiency: pots. ' + en_line
        t[g]['GoodsCaption'] = t[g]['GoodsCaption'].rstrip('\n') + '\n\n' + line

ops, reqs, defs = [], [], []
for lang, path in (('zh', 'msg/zhocn/item_dlc01.msgbnd.dcx'), ('en', 'msg/engus/item_dlc01.msgbnd.dcx')):
    nr, members = fmg(W / f'text/base-{lang}.json')
    for cat in ('GoodsName', 'GoodsInfo', 'GoodsCaption'):
        m = members[cat]
        assert not wt.canon(m['MemberName'].split('\\')[-1]).endswith('dlc01')
        rows = []
        for g in goods:
            assert g not in nr.get(cat, {}), (lang, cat, g)
            rows.append(dict(id=g, occurrence=0, beforeExists=False, before=None, afterExists=True, after=text[lang][g][cat],
                             allowNullPlaceholder=True))
            rec = dict(type='FMGEntry', id=g, physicalPath=path, memberId=m['MemberId'],
                       definitionOwner=f'FMGEntry:{path}:{m["MemberId"]}:{g}', semanticName=text[lang][g]['GoodsName'] + ' ' + cat,
                       consumers=['EquipParamGoods hefty pot text'], remappable=False)
            defs.append(rec)

        ops.append(dict(id=f'text-{lang}-{cat}', kind='FMG_ROWS', path=path,
                        spec=dict(preserveMemberOrder=True, memberId=m['MemberId'], memberName=m['FullName'], rows=rows)))

# ---- item icons: ER's 01_common (the ERR-only two also exist in ER), private atlas when the base lacks them
icons = {g: design[str(g)]['goods']['iconId'] for g in goods}
names = [wt.icon_name(i) for i in icons.values()]
for q, folder in (('h', 'hi'), ('l', 'low')):
    present = wt.base_icon_layouts(b, q, names)
    want = [n for n in names if n not in present]
    if not want:
        continue
    binder, payload, where = wt.icon_layouts(b, q, folder, want)
    for k, layout_name in enumerate(sorted(set(where.values()))):
        layout = pg.extract(binder, layout_name, A / ('icons-' + q))
        xml = Path(layout).read_text('utf-8-sig')
        head = re.search(r'<TextureAtlas\b[^>]*>', xml).group(0)
        if not re.search(r'\bwidth=', head):  # an unsized atlas does not show in the training ground (item-icon-atlas)
            label = f'size-{q}-{k}'
            b.run(['pwsh', '-NoProfile', '-File', str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit/weaponport/atlas-size.ps1"), '-Tpf', payload,
                   '-Texture', layout_name.replace('.layout', '')], label)
            size = (A / 'logs' / (label + '.log')).read_text('utf-8', 'replace').split()[-2:]
            sized = Path(layout).parent / 'sized' / Path(layout).name
            sized.parent.mkdir(exist_ok=True)
            sized.write_text(xml.replace(head, head[:-1].rstrip('/ ') + f' width="{size[0]}" height="{size[1]}">', 1), encoding='utf-8')
            layout = sized
        texture = 'SB_Icon_HeftyPots' + (f'_{k}' if k else '')
        ops.append(dict(id=f'icons-{q}' + (f'-{k}' if k else ''), kind='ICON_IMPORT', path=f'menu/01_common_{q}.tpf.dcx',
                        spec=dict(quality=q, privateAtlas=True, derivePrivateAtlas=True, sourceTextureName=layout_name.replace('.layout', ''),
                                  textureName=texture, memberName=texture + '.layout', memberId=POOL // 100 + k, sourceLayout=str(layout),
                                  payload=str(payload), layoutPhysicalPath=f'menu/01_common_{q}.sblytbnd.dcx',
                                  names=[n for n in want if where.get(n) == layout_name], layoutMemberName=texture + '.layout')))

# ---- knowledge (training-ground) images from ER's 00_solo
from sources import original
jobs = [dict(quality=q, bhd=str(original('er', f'/menu/{folder}/00_solo.tpfbhd')), bdt=str(original('er', f'/menu/{folder}/00_solo.tpfbdt')),
             ids=sorted(icons.values())) for q, folder in (('h', 'hi'), ('l', 'low'))]
job = dict(out=str(A / 'knowledge'), items=jobs)
(A / 'knowledge-job.json').write_text(json.dumps(job, indent=1), encoding='utf-8')
b.run(['pwsh', '-NoProfile', '-File', str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit/weaponport/knowledge.ps1"), '-Job', A / 'knowledge-job.json'], 'knowledge')

(A / 'text-ops.json').write_text(json.dumps(ops, ensure_ascii=False, indent=1), encoding='utf-8')
(A / 'text-definitions.json').write_text(json.dumps(defs, ensure_ascii=False, indent=1), encoding='utf-8')

(A / 'text.json').write_text(json.dumps(text, ensure_ascii=False, indent=1), encoding='utf-8')
print('OPS', [(o['id'], o['kind']) for o in ops])
