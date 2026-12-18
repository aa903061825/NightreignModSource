import collections
import functools
import hashlib
import json
import re
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

P = Path(__file__).resolve().parents[3]
W = Path(__file__).resolve().parent
sys.path.insert(0, str(P / "tools/EldenNR-PortKit"))
sys.path.insert(0, str(P / "tools/EldenNR-PortKit/weaponport"))

import port_gates as pg
from assemble import physical_binder
from core import BINDER, CACHE, ER, ERR, FMG_INVENTORY, Batch, load, save, sha
from sources import original, source_file

from local_batch import LocalBatch
b = LocalBatch(W)
IC = W / "icons"
IC.mkdir(exist_ok=True)
(IC / "layouts").mkdir(exist_ok=True)
(IC / "knowledge").mkdir(exist_ok=True)
NET = P / "tools/BinderMergeTool/bin/Release/net8.0"

TAG = "Spells7"
TITLE = "ERR 法术与祷告 6项移植及既有法术祷告18项平衡修复"
SFX_PATH = "sfx/sfxbnd_commoneffects_dlc01.ffxbnd.dcx"

# ---------------------------------------------------------------------------
# 1. MenuIcons (5 Private Spell Icons 32046..32050 -> SB_ItemIcon_2 + 2 Missing Status Icons 20409, 20928)
# ---------------------------------------------------------------------------
# Find native memberName prefix in menu/01_common_h.sblytbnd.dcx and menu/01_common_l.sblytbnd.dcx
sb_prefixes = {}
for q in ("h", "l"):
    ml_out = IC / f"ml-01-{q}.json"
    if not ml_out.exists():
        b.run([BINDER, "memberlist", b.effective(f"menu/01_common_{q}.sblytbnd.dcx"), ml_out, "shortname"], f"icons/ml-01-{q}", check=False)
    ml = load(ml_out)["Members"]
    sb2 = next(m["FullName"] for m in ml if Path(m["FullName"].replace("\\", "/")).name == "SB_ItemIcon_2.layout")
    sb_prefixes[q] = sb2.rsplit("\\", 1)[0]

def make_filtered_layout(src_layout_path, out_path, rename_map, tex_size=None):
    root = ET.fromstring(Path(src_layout_path).read_text("utf-8-sig"))
    if tex_size:
        root.set("width", str(tex_size[0]))
        root.set("height", str(tex_size[1]))
    kept = []
    for st in list(root.findall("SubTexture")):
        nm = st.attrib.get("name", "")
        if nm in rename_map:
            st.set("name", rename_map[nm])
            kept.append(st)
        else:
            root.remove(st)
    if len(kept) != len(rename_map):
        raise SystemExit(f"Missing SubTextures in {src_layout_path}: wanted {list(rename_map)}, got {[x.attrib['name'] for x in kept]}")
    xml_str = ET.tostring(root, encoding="unicode")
    out_path.write_text(xml_str, encoding="utf-8")
    return out_path

er_hi_tpf = original("er", "/menu/hi/01_common.tpf.dcx")
err_hi_tpf = source_file("menu/hi/01_common.tpf.dcx")

layout_er_07 = make_filtered_layout(
    CACHE / "menu-layouts/h/SB_Icon_07_dlc.layout",
    IC / "layouts/SB_Icon_07_dlc_spells7.layout",
    {
        "MENU_ItemIcon_06806.png": "MENU_ItemIcon_32046.png",
        "MENU_ItemIcon_06800.png": "MENU_ItemIcon_32049.png",
        "MENU_ItemIcon_06854.png": "MENU_ItemIcon_32050.png",
    },
    tex_size=(4096, 2048),
)
layout_err_00 = make_filtered_layout(
    CACHE / "err-menu-layouts/h/SB_Icon_ERR_00.layout",
    IC / "layouts/SB_Icon_ERR_00_spells7.layout",
    {"MENU_ItemIcon_45259.png": "MENU_ItemIcon_32047.png"},
    tex_size=(4096, 2048),
)
layout_err_02 = make_filtered_layout(
    CACHE / "err-menu-layouts/h/SB_Icon_ERR_02.layout",
    IC / "layouts/SB_Icon_ERR_02_spells7.layout",
    {"MENU_ItemIcon_45728.png": "MENU_ItemIcon_32048.png"},
    tex_size=(4096, 2048),
)
layout_st_00 = make_filtered_layout(
    CACHE / "err-menu-layouts/h/SB_Status_00.layout",
    IC / "layouts/SB_Status_00_spells7.layout",
    {"MENU_StatusIcon_20409.png": "MENU_StatusIcon_20409.png"},
    tex_size=(1024, 512),
)
layout_st_err01 = make_filtered_layout(
    CACHE / "err-menu-layouts/h/SB_Status_ERR_01.layout",
    IC / "layouts/SB_Status_ERR_01_spells7.layout",
    {"MENU_StatusIcon_20928.png": "MENU_StatusIcon_20928.png"},
    tex_size=(1024, 512),
)

icon_ops = []
for q in ("h", "l"):
    # 3 spell icon import ops into SB_ItemIcon_2 (preserving top-level BC7 blocks)
    icon_ops.append(dict(
        id=f"icons-spell-er07-{q}",
        kind="ICON_IMPORT",
        path=f"menu/01_common_{q}.tpf.dcx",
        spec=dict(
            quality=q,
            privateAtlas=False,
            requireTargetAtlas=True,
            sourceTextureName="SB_Icon_07_dlc",
            textureName="SB_ItemIcon_2",
            layoutMemberName="SB_ItemIcon_2.layout",
            sourceLayout=str(layout_er_07),
            payload=str(er_hi_tpf),
            layoutPhysicalPath=f"menu/01_common_{q}.sblytbnd.dcx",
            names=["MENU_ItemIcon_32046.png", "MENU_ItemIcon_32049.png", "MENU_ItemIcon_32050.png"],
        ),
    ))
    icon_ops.append(dict(
        id=f"icons-spell-err00-{q}",
        kind="ICON_IMPORT",
        path=f"menu/01_common_{q}.tpf.dcx",
        spec=dict(
            quality=q,
            privateAtlas=False,
            requireTargetAtlas=True,
            sourceTextureName="SB_Icon_ERR_00",
            textureName="SB_ItemIcon_2",
            layoutMemberName="SB_ItemIcon_2.layout",
            sourceLayout=str(layout_err_00),
            payload=str(err_hi_tpf),
            layoutPhysicalPath=f"menu/01_common_{q}.sblytbnd.dcx",
            names=["MENU_ItemIcon_32047.png"],
        ),
    ))
    icon_ops.append(dict(
        id=f"icons-spell-err02-{q}",
        kind="ICON_IMPORT",
        path=f"menu/01_common_{q}.tpf.dcx",
        spec=dict(
            quality=q,
            privateAtlas=False,
            requireTargetAtlas=True,
            sourceTextureName="SB_Icon_ERR_02",
            textureName="SB_ItemIcon_2",
            layoutMemberName="SB_ItemIcon_2.layout",
            sourceLayout=str(layout_err_02),
            payload=str(err_hi_tpf),
            layoutPhysicalPath=f"menu/01_common_{q}.sblytbnd.dcx",
            names=["MENU_ItemIcon_32048.png"],
        ),
    ))
    # 2 private status icon atlases for 20409 and 20928
    icon_ops.append(dict(
        id=f"icons-status-20409-{q}",
        kind="ICON_IMPORT",
        path=f"menu/01_common_{q}.tpf.dcx",
        spec=dict(
            quality=q,
            privateAtlas=True,
            derivePrivateAtlas=True,
            sourceTextureName="SB_Status_00",
            textureName="SB_StatusIcon_Spells7_0",
            memberName=sb_prefixes[q] + "\\SB_StatusIcon_Spells7_0.layout",
            layoutMemberName="SB_StatusIcon_Spells7_0.layout",
            memberId=123100,
            sourceLayout=str(layout_st_00),
            payload=str(err_hi_tpf),
            layoutPhysicalPath=f"menu/01_common_{q}.sblytbnd.dcx",
            names=["MENU_StatusIcon_20409.png"],
        ),
    ))
    icon_ops.append(dict(
        id=f"icons-status-20928-{q}",
        kind="ICON_IMPORT",
        path=f"menu/01_common_{q}.tpf.dcx",
        spec=dict(
            quality=q,
            privateAtlas=True,
            derivePrivateAtlas=True,
            sourceTextureName="SB_Status_ERR_01",
            textureName="SB_StatusIcon_Spells7_1",
            memberName=sb_prefixes[q] + "\\SB_StatusIcon_Spells7_1.layout",
            layoutMemberName="SB_StatusIcon_Spells7_1.layout",
            memberId=123101,
            sourceLayout=str(layout_st_err01),
            payload=str(err_hi_tpf),
            layoutPhysicalPath=f"menu/01_common_{q}.sblytbnd.dcx",
            names=["MENU_StatusIcon_20928.png"],
        ),
    ))

# ---------------------------------------------------------------------------
# 2. Knowledge Icons (MENU_Knowledge_32046..32050.tpf.dcx in menu/00_solo_{h,l})
# ---------------------------------------------------------------------------
KNOWLEDGE_MAP = [
    (6806, 32046),
    (45259, 32047),
    (45728, 32048),
    (6800, 32049),
    (6854, 32050),
]
know_ps = f"""
$ErrorActionPreference='Stop'
[Reflection.Assembly]::LoadFrom('{NET}/SoulsFormats.dll')|Out-Null
[void][Runtime.InteropServices.NativeLibrary]::Load('{NET}/oo2core_9_win64.dll')
$r=[SoulsFormats.BXF4Reader]::new('{ERR}/menu/hi/00_solo.tpfbhd','{ERR}/menu/hi/00_solo.tpfbdt')
$res=@()
try {{
  $pairs=@(
    @{{src=6806;dst=32046}},
    @{{src=45259;dst=32047}},
    @{{src=45728;dst=32048}},
    @{{src=6800;dst=32049}},
    @{{src=6854;dst=32050}}
  )
  foreach($p in $pairs) {{
    $sn='MENU_Knowledge_'+([int]$p.src).ToString('00000')+'.tpf.dcx'
    $dnBase='MENU_Knowledge_'+([int]$p.dst).ToString('00000')
    $dn=$dnBase+'.tpf.dcx'
    $loose='{ERR}/menu/deploy/projects/ELDENRINGReforged/solo/'+$sn
    if(Test-Path -LiteralPath $loose) {{
      $bytes=[IO.File]::ReadAllBytes($loose)
    }} else {{
      $f=@($r.Files|Where-Object {{[IO.Path]::GetFileName($_.Name) -ieq $sn}})[0]
      $bytes=$r.ReadFile($f)
    }}
    $tpf=[SoulsFormats.TPF]::Read($bytes)
    if($tpf.Textures.Count -ne 1) {{ throw "Expected 1 texture in $sn" }}
    $tpf.Textures[0].Name=$dnBase
    foreach($q in @('h','l')) {{
      $out='{IC / "knowledge"}/'+$q+'-'+$dn
      $tpf.Write($out)
      $chk=[SoulsFormats.TPF]::Read($out)
      if($chk.Textures.Count -ne 1 -or $chk.Textures[0].Name -cne $dnBase -or $chk.Textures[0].Bytes.Length -eq 0) {{
        throw "Closed TPF check failed for $out"
      }}
      $res+=@{{quality=$q;iconId=[int]$p.dst;name=$dn;payload=$out;sha256=(Get-FileHash -LiteralPath $out).Hash.ToLowerInvariant()}}
    }}
  }}
}} finally {{ $r.Dispose() }}
$res|ConvertTo-Json -Depth 6|Set-Content -LiteralPath '{IC / "knowledge/knowledge-members.json"}' -Encoding utf8
"""
subprocess.run(["pwsh", "-NoProfile", "-Command", know_ps], check=True)
knowledge_members = load(IC / "knowledge/knowledge-members.json")
print(f"Prepared {len(knowledge_members)} closed Knowledge TPF members!")

# ---------------------------------------------------------------------------
# 3. Trilingual FMG_ROWS (zhocn, engus, zhotw item_dlc01.msgbnd.dcx)
# ---------------------------------------------------------------------------
TW_SC_LEAKS = set(
    "圣愿涂恒蝎杰范丑尸并冲御脏尽划汇赞尝摆术几胜获别筑辟纤签坛启"
    "体双铁剑枪战护赐遗渊难选设关闭确奖励击杀伤统计语装观圆厅链坠简团员号码"
    "气无时显晓暂权条来极构样档检树栏欢残毁决没冻减凤凭凯凿则刚创删剂剥剧动劲劳势"
    "区医华协单卖卢卫却厂厉压厌参变叙叶叹听鸣咏哑"
    "马鱼鸟鸦鹰麦黄齐齿龄龟盘轮辅轻载较辉辑输转轰软轴斩断"
)

SPELL_TEXTS = {
    12310000: {
        "zhocn": (
            "引力球",
            "释放重力球接连拉近敌人，再引发爆炸",
            "其中一种控制重力的辉石魔法。\n\n能释放重力球，接连拉近敌人，\n最后再引发爆炸。\n借由蓄力能增加前进距离，与拉近敌人的次数。\n\n据说源自坠星兽物的故乡──\n那存在于遥远彼端的无光黑暗。",
        ),
        "engus": (
            "Gravitational Missile",
            "Fires a bolt of gravity that pulls in enemies before exploding",
            "One of the glintstone sorceries that manipulates gravitational forces.\n\nFires a gravitational projectile that pulls in enemies before finally exploding.\nCharging extends reach of projectile and number of inward pulls.\n\nSaid to have originated in the lightless dark far beyond—the home of the fallingstar beasts.",
        ),
        "zhotw": (
            "引力球",
            "釋放重力球接連拉近敵人，再引發爆炸",
            "其中一種控制重力的輝石魔法。\n\n能釋放重力球，接連拉近敵人，\n最後再引發爆炸。\n藉由蓄力能增加前進距離，與拉近敵人的次數。\n\n據說源自墜星獸物的故鄉──\n那存在於遙遠彼端的無光黑暗。",
        ),
    },
    12310001: {
        "zhocn": (
            "日蚀剑刃",
            "为右手武器附加褪去色彩的日蚀火焰与死亡之力",
            "侍奉死亡的人物施展的魔法。\n\n能以褪去色彩的日蚀火焰缠绕右手武器，\n赋予圣属性攻击力与骤死量表累积。\n可以在走动的同时执行。\n\n传闻曾有一位半神为求恩惠而追逐蚀日──\n然而它也如同群星一般，始终不为所动。",
        ),
        "engus": (
            "Eclipsed Blade",
            "Enchants right-hand armament with flames of the eclipsed sun",
            "Sorcery of the servants of Death.\n\nEnchants armament held in the right hand with flames of the eclipsed sun, drained of color, granting holy affinity and death blight buildup.\nThis sorcery can be cast while in motion.\n\nRumors say that a demigod sought the eclipsed sun in pursuit of a favor. Like the stars, however, it remained unmoving.",
        ),
        "zhotw": (
            "日蝕劍刃",
            "為右手武器附加褪去色彩的日蝕火焰與死亡之力",
            "侍奉死亡的人物施展的魔法。\n\n能以褪去色彩的日蝕火焰纏繞右手武器，\n賦予聖屬性攻擊力與驟死量表累積。\n可以在走動的同時執行。\n\n傳聞曾有一位半神為求恩惠而追逐蝕日──\n然而它也如同群星一般，始終不為所動。",
        ),
    },
    12310002: {
        "zhocn": (
            "银色调和",
            "提升自身造成的异常状态累积，并减轻受到的异常状态累积",
            "魔法镇瑟利亚的其中一种黑夜魔法。\n\n以隐秘知识调和自身，\n提升自身攻击造成的异常状态累积，\n同时减轻自身受到的异常状态累积。\n\n虽鲜有人尝试，但吞食银色泪滴的物质，\n或将把禁忌之秘铭刻于心──\n那是唯有未曾真正活过的生命方能窥见的真相。",
        ),
        "engus": (
            "Silver Attunement",
            "Increases status buildup inflicted and status resistances",
            "One of the night sorceries of Sellia, Town of Sorcery.\n\nAttunes self with secret knowledge, increasing status buildup inflicted and alleviating status buildup received.\n\nThough rarely attempted, ingesting the substance of a silver tear may imprint forbidden secrets upon the mind, truths gleaned only from a life not truly lived.",
        ),
        "zhotw": (
            "銀色調和",
            "提升自身造成的異常狀態累積，並減輕受到的異常狀態累積",
            "魔法鎮瑟利亞的其中一種黑夜魔法。\n\n以隱秘知識調和自身，\n提升自身攻擊造成的異常狀態累積，\n同時減輕自身受到的異常狀態累積。\n\n雖鮮有人嘗試，但吞食銀色淚滴的物質，\n或將把禁忌之秘銘刻於心──\n那是唯有未曾真正活過的生命方能窺見的真相。",
        ),
    },
    12310003: {
        "zhocn": (
            "米丽安的消失",
            "溶入辉石烟雾，隐藏自己的身影",
            "侍奉卡利亚王室的魔法教授的招式。\n\n能溶入辉石烟雾，隐藏自己的身影，\n片刻之后会再次现身。\n能以前后、左右控制现身的位置。\n\n据说书斋管理员精通此魔法，\n因此以她的名字命名。",
        ),
        "engus": (
            "Miriam's Vanishing",
            "Conceals self in a glintstone haze",
            "Sorcery of a preceptor who served the Carian royal family.\n\nUsed to conceal oneself in a glintstone haze, reappearing after a few seconds have passed. Directional inputs determine where one will reappear.\n\nThe curator of the study hall was such a master of this sorcery that it now bears her name.",
        ),
        "zhotw": (
            "米麗安的消失",
            "溶入輝石煙霧，隱藏自己的身影",
            "侍奉卡利亞王室的魔法教授的招式。\n\n能溶入輝石煙霧，隱藏自己的身影，\n片刻之後會再次現身。\n能以前後、左右控制現身的位置。\n\n據說書齋管理員精通此魔法，\n因此以她的名字命名。",
        ),
    },
    12310004: {
        "zhocn": (
            "小黄金树",
            "持续恢复周围我方人物的血量",
            "玛莉卡女王藏匿的祷告。\n仅有温柔，没有律法的黄金。\n\n能形成小型黄金树的幻影，\n持续恢复周围我方人物的血量。\n\n玛莉卡用黄金包围了故乡的村落──\n即使祂明白，该疗愈的人们早已不在。",
        ),
        "engus": (
            "Minor Erdtree",
            "Continuously heals allies in the area",
            "Secret incantation of Queen Marika.\nOnly the kindness of gold, without Order.\n\nCreates a small, illusory Erdtree that continuously restores the HP of nearby allies.\n\nMarika bathed the village of her home in gold, knowing full well that there was no one to heal.",
        ),
        "zhotw": (
            "小黃金樹",
            "持續恢復周圍我方人物的ＨＰ",
            "瑪莉卡女王藏匿的禱告。\n僅有溫柔，沒有律法的黃金。\n\n能形成小型黃金樹的幻影，\n持續恢復周圍我方人物的ＨＰ。\n\n瑪莉卡用黃金包圍了故鄉的村落──\n即使祂明白，該療癒的人們早已不在。",
        ),
    },
    12310005: {
        "zhocn": (
            "王之疗愈",
            "包含周围我方人物，治愈中毒、出血、催眠并提升抗性",
            "双指特别赐予\n具有为王器量的褪色者的祷告。\n\n能包含周围我方人物，\n减轻中毒、出血、催眠量表的累积并治愈上述异常状态，\n同时提升免疫力、健壮度与理智度。\n\n持续执行的期间能维持祷告状态，不会生效。",
        ),
        "engus": (
            "Lord's Aid",
            "Cures poison, blood loss, and sleep for self and allies, raising resistances",
            "Incantation bestowed by the Two Fingers upon the Tarnished deemed worthy of becoming a lord.\n\nAlleviates buildup of and cures poison, blood loss, and sleep for the caster and nearby allies, while also raising immunity, robustness, and focus.\n\nHold to continue praying and delay activation.",
        ),
        "zhotw": (
            "王之療癒",
            "包含周圍我方人物，治癒中毒、出血、催眠並提升抗性",
            "雙指特別賜予\n具有為王器量的褪色者的禱告。\n\n能包含周圍我方人物，\n減輕中毒、出血、催眠量表的累積並治癒上述異常狀態，\n同時提升免疫力、健壯度與理智度。\n\n持續執行的期間能維持禱告狀態，不會生效。",
        ),
    },
}


V4_DESC = {
    12310000: {
        "zhocn": "控制重力的辉石魔法。\n\n释放重力球，接连拉近敌人，最后再引发爆炸。蓄力能增加前进距离与拉近敌人的次数。\n· 造成魔力属性伤害。",
        "engus": "One of the glintstone sorceries that manipulates gravitational forces.\n\nFires a gravitational projectile that pulls in enemies before finally exploding. Charging extends reach of projectile and number of inward pulls.\n· Deals magic damage.",
        "zhotw": "控制重力的輝石魔法。\n\n釋放重力球，接連拉近敵人，最後再引發爆炸。蓄力能增加前進距離與拉近敵人的次數。\n· 造成魔力屬性傷害。",
    },
    12310001: {
        "zhocn": "侍奉死亡的人物施展的魔法。\n\n以褪去色彩的日蚀火焰缠绕右手武器，可以走动施展。\n· 武器附加圣属性攻击力。\n· 武器能累积骤死异常状态。",
        "engus": "Sorcery of the servants of Death.\n\nEnchants armament held in the right hand with flames of the eclipsed sun, drained of color. This sorcery can be cast while in motion.\n· Weapon inflicts holy damage.\n· Weapon causes death blight buildup.",
        "zhotw": "侍奉死亡的人物施展的魔法。\n\n以褪去色彩的日蝕火焰纏繞右手武器，可以走動施展。\n· 武器附加聖屬性攻擊力。\n· 武器能累積驟死異常狀態。",
    },
    12310002: {
        "zhocn": "魔法镇瑟利亚的黑夜魔法。\n\n以隐秘知识调和自身。\n· 提升造成的异常状态累积，并减轻受到的异常状态累积。",
        "engus": "One of the night sorceries of Sellia, Town of Sorcery.\n\nAttunes self with secret knowledge.\n· Increases status buildup inflicted and alleviates status buildup received.",
        "zhotw": "魔法鎮瑟利亞的黑夜魔法。\n\n以隱秘知識調和自身。\n· 提升造成的異常狀態累積，並減輕受到的異常狀態累積。",
    },
    12310003: {
        "zhocn": "侍奉卡利亚王室的魔法教授的招式。\n\n溶入辉石烟雾，隐藏自己的身影，片刻之后会再次现身。能以前后、左右控制现身的位置。",
        "engus": "Sorcery of a preceptor who served the Carian royal family.\n\nConceals oneself in a glintstone haze, reappearing after a few seconds have passed. Directional inputs determine where one will reappear.",
        "zhotw": "侍奉卡利亞王室的魔法教授的招式。\n\n溶入輝石煙霧，隱藏自己的身影，片刻之後會再次現身。能以前後、左右控制現身的位置。",
    },
    12310004: {
        "zhocn": "玛莉卡女王藏匿的祷告。\n\n形成小型黄金树的幻影。\n· 持续恢复周围我方人物的血量。",
        "engus": "Secret incantation of Queen Marika.\n\nCreates a small, illusory Erdtree.\n· Continuously restores the HP of nearby allies.",
        "zhotw": "瑪莉卡女王藏匿的禱告。\n\n形成小型黃金樹的幻影。\n· 持續恢復周圍我方人物的ＨＰ。",
    },
    12310005: {
        "zhocn": "双指特别赐予具有为王器量的褪色者的祷告。\n\n包含周围我方人物，减轻中毒、出血、催眠量表的累积，并治愈异常状态中毒。持续执行的期间能维持祷告状态，不会生效。\n· 一段时间内提升免疫力、健壮度与理智度，并持续减轻猩红腐败、冻伤、发狂量表的累积。",
        "engus": "Incantation bestowed by the Two Fingers upon the Tarnished deemed worthy of becoming a lord.\n\nAlleviates buildup of poison, blood loss, and sleep for the caster and nearby allies. Additionally, cures poison. Hold to continue praying and delay activation.\n· Temporarily raises immunity, robustness, and focus, and continuously alleviates scarlet rot, frostbite, and madness buildup.",
        "zhotw": "雙指特別賜予具有為王器量的褪色者的禱告。\n\n包含周圍我方人物，減輕中毒、出血、催眠量表的累積，並治癒異常狀態中毒。持續執行的期間能維持禱告狀態，不會生效。\n· 一段時間內提升免疫力、健壯度與理智度，並持續減輕猩紅腐敗、凍傷、發狂量表的累積。",
    },
}
for rid, loc_map in V4_DESC.items():
    for loc, desc in loc_map.items():
        SPELL_TEXTS[rid][loc] = (SPELL_TEXTS[rid][loc][0], desc, desc)

# 青蓝之海 4240 — FP restore is allies-only and the elemental vulnerability enemies-only (rows edited only where they exist)
SEA_TEXTS_4240 = {
    "zhocn": "直接从辉石源流中汲取魔力的魔法。\n\n创造一片小水潭，效果影响其中的人物。\n· 持续恢复我方人物的专注值，并降低敌人的属性减伤率。",
    "engus": "Sorcery that draws directly from the primeval current.\n\nForms a small pool of energy that affects those within.\n· Continuously restores the FP of allies and decreases the elemental damage negation of foes.",
}

# Pre-validate engus (no CJK) and zhotw (zero TW_SC_LEAKS, no English fallback)
for rid, loc_map in list(SPELL_TEXTS.items()) + [(4240, {k: (v,) for k, v in SEA_TEXTS_4240.items()})]:
    for s in loc_map["engus"]:
        if re.search(r"[\u3040-\u30ff\u4e00-\u9fff]", s):
            raise SystemExit(f"CJK leak in engus {rid}: {s}")
    for s in loc_map.get("zhotw", ()):
        leaks = [c for c in s if c in TW_SC_LEAKS]
        if leaks:
            raise SystemExit(f"SC leak {leaks} in zhotw {rid}: {s}")
    for s in loc_map["zhocn"]:
        if "<img" in s or "%" in s or "真实伤害" in s or "法力值" in s:
            raise SystemExit(f"Copywriting violation in zhocn {rid}: {s}")

fmg_ops = []
fmg_defs = []
KINDLING_TEXTS_7440 = {
    "zhocn": {
        "MagicInfo.fmg": "黄金树信仰的祷告。\n\n凝聚灵魂之火，照亮周围并庇护附近我方人物。锁定目标时，火焰会停留在目标附近。\n· 提升血量上限与恢复效果，并持续恢复血量。\n· 造成圣属性伤害。",
        "MagicCaption.fmg": "黄金树信仰的祷告。\n\n凝聚灵魂之火，照亮周围并庇护附近我方人物。锁定目标时，火焰会停留在目标附近。\n· 提升血量上限与恢复效果，并持续恢复血量。\n· 造成圣属性伤害。",
    },
    "engus": {
        "MagicInfo.fmg": "Conjures spirit-imbued flame to illuminate an area, raising max HP and HP restoration while continuously restoring HP for nearby allies\n\n· Inflicts holy damage",
        "MagicCaption.fmg": "An incantation of Erdtree Worship.\n\nConjures a spirit-imbued flame that drifts before you, illuminating the area. Allies in the vicinity gain increased maximum HP, improved HP restoration, and continuous HP recovery.\nWhen locked onto a foe, the spirit will attempt to linger near it.\n\nGreat roots lay entwined beneath the soil, each a river through which spirits flow to the Erdtree. It is these spirits that manifest as great avatars to keep the golden peace.",
    },
    "zhotw": {
        "MagicName.fmg": "引魂聖火",
        "MagicInfo.fmg": "黃金樹信仰的禱告。\n\n凝聚靈魂之火，照亮周圍並庇護附近我方人物。鎖定目標時，火焰會停留在目標附近。\n· 提升ＨＰ上限與恢復效果，並持續恢復ＨＰ。\n· 造成聖屬性傷害。",
        "MagicCaption.fmg": "黃金樹信仰的禱告。\n\n凝聚靈魂之火，照亮周圍並庇護附近我方人物。鎖定目標時，火焰會停留在目標附近。\n· 提升ＨＰ上限與恢復效果，並持續恢復ＨＰ。\n· 造成聖屬性傷害。",
    },
}
for s in KINDLING_TEXTS_7440["engus"].values():
    if re.search(r"[\u3040-\u30ff\u4e00-\u9fff]", s):
        raise SystemExit(f"CJK leak in engus 7440: {s}")
for s in KINDLING_TEXTS_7440["zhotw"].values():
    leaks = [c for c in s if c in TW_SC_LEAKS]
    if leaks:
        raise SystemExit(f"SC leak {leaks} in zhotw 7440: {s}")
for s in KINDLING_TEXTS_7440["zhocn"].values():
    if "<img" in s or "%" in s or "真实伤害" in s or "法力值" in s:
        raise SystemExit(f"Copywriting violation in zhocn 7440: {s}")

for loc in ("zhocn", "engus", "zhotw"):
    fmg_rel = f"msg/{loc}/item_dlc01.msgbnd.dcx"
    inv = load(W / f"inspect/nr-item-{loc}.json")
    desired_by_cat = {
        "MagicName": {rid: SPELL_TEXTS[rid][loc][0] for rid in sorted(SPELL_TEXTS)},
        "GoodsName": {rid: SPELL_TEXTS[rid][loc][0] for rid in sorted(SPELL_TEXTS)},
        "MagicInfo": {rid: SPELL_TEXTS[rid][loc][1] for rid in sorted(SPELL_TEXTS)},
        "GoodsInfo": {rid: SPELL_TEXTS[rid][loc][1] for rid in sorted(SPELL_TEXTS)},
        "MagicCaption": {rid: SPELL_TEXTS[rid][loc][2] for rid in sorted(SPELL_TEXTS)},
        "GoodsCaption": {rid: SPELL_TEXTS[rid][loc][2] for rid in sorted(SPELL_TEXTS)},
    }
    for m in inv["Members"]:
        cat = m["MemberName"].replace("_dlc01", "").replace("_dlc02", "").replace(".fmg", "")
        if cat not in desired_by_cat:
            continue
        before_rows = {r["RowId"]: r for r in m.get("Rows", []) if r.get("Occurrence", 0) == 0}
        out_rows = []
        row_items = dict(desired_by_cat[cat])
        if m["MemberName"] in KINDLING_TEXTS_7440[loc]:
            row_items[7440] = KINDLING_TEXTS_7440[loc][m["MemberName"]]
        if cat in ("MagicInfo", "MagicCaption") and loc in SEA_TEXTS_4240 and 4240 in before_rows:
            row_items[4240] = SEA_TEXTS_4240[loc]
        for rid, txt in sorted(row_items.items()):
            old = before_rows.get(rid)
            out_rows.append(dict(
                id=rid,
                occurrence=0,
                beforeExists=old is not None,
                before=old["Text"] if old else None,
                afterExists=True,
                after=txt,
                allowNullPlaceholder=old is None or old["Text"] is None,
            ))
            if rid in SPELL_TEXTS or old is None:
                en_label = SPELL_TEXTS[rid]["engus"][0] if rid in SPELL_TEXTS else "Kindling Spirit"
                rec = dict(
                    type="FMGEntry",
                    id=rid,
                    physicalPath=fmg_rel,
                    memberId=m["MemberId"],
                    definitionOwner=f"FMGEntry:{fmg_rel}:{m['MemberId']}:{rid}",
                    semanticName=f"[{TAG} {loc}] {en_label} {m['MemberName']}"[:60],
                    consumers=[f"{TAG} {loc} spell/goods text"],
                    remappable=False,
                )
                fmg_defs.append(rec)
        fmg_ops.append(dict(
            id=f"text-{loc}-{m['MemberName']}",
            kind="FMG_ROWS",
            path=fmg_rel,
            spec=dict(preserveMemberOrder=True, memberId=m["MemberId"], memberName=m["FullName"], rows=out_rows),
        ))

print(f"Prepared {len(fmg_ops)} trilingual FMG_ROWS ops ({len(fmg_defs)} FMGEntry defs)!")


changes = []
definitions = []
def add_change(oid, kind, path, spec, purpose):
    changes.append(dict(id=oid,kind=kind,path=path,spec=spec,purpose=purpose))

def add_binder_member(oid, path, name, mid, payload, flags=2, extra=None, reserved=True):
    spec = dict(
        memberId=mid,
        memberName=name,
        memberFlags=flags,
        requireExactId=True,
        beforeSha256=None,
        acceptedSha256=sha(payload),
        payload=str(payload),
    )
    spec.update(extra or {})
    add_change(oid, "BINDER_MEMBER", path, spec, "Private source-bound member " + name.replace("\\", "/").split("/")[-1])
# 4.1 PARAM_ROWS
param_rows = load(W / "param-rows-final.json")
param_rows = param_rows["rows"] if isinstance(param_rows, dict) else param_rows
add_change("parameters", "PARAM_ROWS", "regulation.bin", dict(rows=param_rows), "Six private spells/incantations, bullet/attack/buff closures, and catalyst table drops")

if (W / "balance-param-rows.json").exists():
    bal_rows = load(W / "balance-param-rows.json")
    add_change("spell-balance-v3", "PARAM_ROWS", "regulation.bin", dict(rows=bal_rows), "Rebalance and repair 18 existing ported spells/incantations")

# 4.2 PRIVATE_FILE (streamed WEMs)
for x in load(W / "audio/files.json"):
    add_change(
        "private-" + Path(x["path"]).stem,
        "PRIVATE_FILE",
        x["relative"],
        dict(privateOwner=True, beforeSha256=None, acceptedSha256=x["sha256"], payload=x["path"]),
        "Private streamed WEM media",
    )

# 4.3 Private TAE groups (a192, a199, a11, a18, a19, a74) + physical HKX clips
c0000_ml = pg.memberlist(b.effective("chr/c0000.anibnd.dcx"), IC / "ml-c0000")
tae_prefix = next(m["FullName"] for m in c0000_ml.values() if Path(m["FullName"].replace("\\", "/")).name == "a00.tae").rsplit("\\", 1)[0]

GROUP_LABELS = [
    (192, "Gravitational Missile"),
    (199, "Eclipsed Blade"),
    (11,  "Silver Attunement"),
    (18,  "Miriam's Vanishing"),
    (19,  "Minor Erdtree"),
    (74,  "Lord's Aid"),
]
for grp, glabel in GROUP_LABELS:
    tf = W / "actions" / f"a{grp}.tae"
    add_binder_member(f"tae-{grp}", "chr/c0000.anibnd.dcx", tae_prefix + f"\\a{grp}.tae", 5000000 + grp, tf)
    definitions.append(dict(
        type="PlayerAction",
        id=grp,
        physicalPath="chr/c0000.anibnd.dcx",
        definitionOwner=f"TAE:chr/c0000.anibnd.dcx:a{grp}",
        semanticName=f"[{TAG}] {glabel} private cast actions",
        consumers=["Magic.refType", "HKS", "CMSG"],
        remappable=False,
    ))

for hf in sorted((W / "actions/hkx").glob("*.hkx")):
    grp, aid = map(int, hf.stem[1:].split("_"))
    add_binder_member(
        "physical-" + hf.stem,
        physical_binder(b, grp),
        f"N:\\FDP\\data\\INTERROOT_win64\\chr\\c0000\\hkx\\a{grp:03d}\\{hf.name}",
        1000000000 + grp * 1000000 + aid,
        hf,
    )

# 4.4 BEHAVIOR_ROUTE_RECIPE & HKS_FUNCTIONS
add_change("behavior", "BEHAVIOR_ROUTE_RECIPE", "chr/c0000.behbnd.dcx", load(W / "runtime/behavior-spec.json"), "IndexMagicType 10-way private spell CMSG routes")
add_change("hks", "HKS_FUNCTIONS", "action/script/c0000.hks", load(W / "runtime/hks-functions-spec.json"), "Private spell group/canonical/route/opposite-weapon dispatch")

# 4.5 ICON_IMPORT + MenuIcon definitions + FMG_ROWS + Knowledge BXF4 pairs
for op in icon_ops:
    add_change(op["id"], op["kind"], op["path"], op["spec"], "Spell item icons and private status buff icons")
for q in ("h", "l"):
    for ic_id in range(32046, 32051):
        definitions.append(dict(
            type="MenuIcon",
            id=ic_id,
            physicalPath=f"menu/01_common_{q}.sblytbnd.dcx",
            scope="SB_ItemIcon_2.layout",
            definitionOwner=f"ICON:menu/01_common_{q}.sblytbnd.dcx:SB_ItemIcon_2.layout:{ic_id}",
            semanticName=f"[{TAG}] MENU_ItemIcon_{ic_id:05d}.png",
            consumers=["Magic.iconId", "EquipParamGoods.iconId"],
            remappable=False,
        ))

for op in fmg_ops:
    add_change(op["id"], op["kind"], op["path"], op["spec"], "Trilingual spell and goods names/info/captions")
definitions.extend(fmg_defs)
for x in knowledge_members:
    q = x["quality"]
    hdr, dat = f"menu/00_solo_{q}.tpfbhd", f"menu/00_solo_{q}.tpfbdt"
    for part, path in (("header", hdr), ("data", dat)):
        add_binder_member(
            f"knowledge-{q}-{x['iconId']}-{part}",
            path,
            x["name"],
            123100 + x["iconId"],
            x["payload"],
            2,
            dict(bxfPair=dict(outputPart=part, header=hdr, data=dat), requireExactId=False, preserveMemberOrder=True),
            reserved=False,
        )

# 4.6 Private FXRs + ResourceLists in sfx/sfxbnd_commoneffects_dlc01.ffxbnd.dcx (inside reserved 95900..95999 & 495900..495999!)
SFX_MEMBER_BASE = 95900
for ix, x in enumerate(load(W / "fxr/converted.json")):
    new_id = x["targetId"]
    fxname = f"f{new_id:09d}.fxr"
    resname = f"f{new_id:09d}.ffxreslist"
    full = x["member"]["FullName"].replace(x["member"]["Name"], fxname)
    rfull = x["resourceMember"]["FullName"].replace(x["resourceMember"]["Name"], resname)
    add_binder_member(f"fxr-{new_id}", SFX_PATH, full, SFX_MEMBER_BASE + ix, x["converted"], x["member"]["Flags"])
    add_binder_member(f"reslist-{new_id}", SFX_PATH, rfull, 400000 + SFX_MEMBER_BASE + ix, x["resConverted"], x["resourceMember"]["Flags"])
    definitions.append(dict(
        type="FXR",
        id=new_id,
        physicalPath=SFX_PATH,
        definitionOwner=f"FXR:{new_id}",
        semanticName=f"[{TAG}] source FXR {x['id']}",
        consumers=["Private TAE/Magic/Bullet/SpEffectVfx closure"],
        remappable=False,
    ))

# 4.7 WWISE_OBJECTS in sd/cs_main.bnk
audio = load(W / "audio/batch.json")
if audio["objects"]:
    add_change("audio", "WWISE_OBJECTS", "sd/cs_main.bnk", audio, "Typed private Wwise playback closure with external streaming media")

(W / 'effects.json').write_text(json.dumps(changes,ensure_ascii=False,indent=2),encoding='utf-8')
