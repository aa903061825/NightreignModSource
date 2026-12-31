# 天赋树、出击和转职

`data/hero_trees.json` 是十名角色实际使用的树定义，含分支、节点消耗、互斥选择、效果编号和卡片文字。`start-rows.json` 记录出击与转职差值和初始武器，`weapon-copies.json` 指定武器副本。`carry-slots.json`、`class-stats.json` 分别限制携带栏和冲突属性，`pick-order-t44.json`、`carry-order-v44.json` 固定旧选择的顺序，`schools_spec.json` 规定法术学派和信仰分组。`inflict-fix-rows.json` 只列需要纠正的异常累积字段。

## 生成树

1. 用 Python 3.11 安装 numpy、Pillow，将 NotoSerifSC-Regular.ttf 放在 `inputs/`。图标按本副本深渊的 yongye_icons.h 核对，生成头文件无需菜单图。
2. 复用附带的树可直接运行 `py -3 scripts/tree/tree_gen.py`，得到 `out/yongye_tree.h`。默认输入会再应用 `data/card_edits.json` 的卡片修订。`tree_v11_content.py` 定义节点和英雄信息，`tree_v11_gen.py` 排列分支并验证图标，`card_fit.py` 检查卡片宽度。生成的表由 [Abyss](../../native/Abyss/) 使用。
3. 如果需要从设计脚本重新编辑，先运行 `py -3 scripts/tree/trees.py`。它调用 `tree_ut.py`，覆盖上述树、出击行与武器复制方案，再执行第 2 步。另备 `inputs/EquipParamWeapon.jsonl`（每行 id 和 cells）、`inputs/hero-relic-lines.md`、`inputs/scripts/hero_trees_v12.json`（旧树原生绝招）、`inputs/data/` 下的 `nr-zhocn-item-fmg.json`、`skill-weapon-compat.json`、`r25-gear-view.json`、`r27-carry-icons.json`、`r34-relic-gear.json`，以及 `data/v32-gear.json`、`data/pots-v44.json`、`data/inv/hero-status{,-malenia}.json`。这些文件分别提供装备、兼容性、图标、遗物、壶和角色基准值。
4. 可选的 `py -3 scripts/tree/tree_remap.py` 将新头与自备的 `data/yongye_tree.t46-shipped.h` 以及 `t51` 到 `t71` 的同名头文件按角色、同名节点次序对齐，输出 `out/yongye_tree_prev.h`。

## 出击与合并

- `py -3 expedition/heroes_reg.py` 读带前置遗物效果的 `reg/t4/regulation.bin`、上述出击方案和 `data/inv/{hero-status,sp-all,wep-all,prot-resident}.json`，输出 `reg/heroes-on-t4.json`。用 [参数 CLI](../../tools/Nightreign-Regulation-CLI/) 应用。转职按等级改 HeroStatus，节点标记、技能与攻击分别落在 SpEffect、Behavior 和 Bullet 等表。
- 合并已制作好的文件时，准备 `files.json` 数组，每项的 `rel` 是游戏内相对路径，`base269`、`tree`、`beta10` 分别指向共同祖先、天赋分支和接收端。`py -3 expedition/hks_merge.py` 使用 Git 三方合并，并叠加 `inputs/relic/c0000.hks`，输出 `hks/c0000.hks`。它要求接收端与脚本的哈希和三处冲突吻合。
- `py -3 expedition/bnd_merge.py` 调用 [BinderMergeTool](../../tools/BinderMergeTool/) 处理动作、图集、特效及消息容器。消息包预先用 `threewayaudit` 写 `bnd/audit/<相对路径中的斜杠换成双下划线>.json`。遇到同一 FMG 双方修改，由 `expedition/fmg3.ps1` 调用 SoulsFormats 逐条合入 `bnd/out/`。仪式台事件采用[遗物](../relics/)中的旗标 7434。

## 全知学派与全能信仰

两项选择各提升 12% 威力，不提高特定学派的掉落率。数据在 data/schools_spec.json 和十名角色的选项中。参数操作见 [all_schools.json](all_schools.json)。重算用 `py -3 all_schools.py <改动前的参数文件> <新目录> <NR字段定义目录>`，需先构建 InspectParamRows。

布局可运行 `py -3 scripts/tree/even_layout.py`。动作、特效脚本见 [authoring](authoring/)，按 [通用说明](../README.md) 准备本地输入。

- `raider-abilities` 在输入目录的 `source` 下读取本地 TAE、行为图、`physical` 动作和 `names.txt`。用 `py -3 actions.py 输入目录` 生成动作，`py -3 graph.py 输入目录` 生成行为。需要 TaeEventDump、TaeMergeTool 和 HavokGraphMergeTool。
- `recluse-cocktail-buffs` 用 `pwsh -File generate.ps1 -SourcePath 路径` 处理对应版本的 c0000.anibnd.dcx。需 BinderMergeTool 和 TaeExactEventEditTool。脚本校验原始容器和 14 个 TAE 成员的变更范围。
- `astra-starlight` 从 `tae-src` 读取 13 个本地 TAE 文件。执行 `py -3 redirect.py` 将指定的 Type 96 特效编号替换成自用编号，保留原件。

## 野兽与追踪者

野兽连续踢墙跳跃的片段用于 `c9997.hks`。天赋树 71 将踢墙跳跃并入绝招，兽口衔剑改为零点。旧存档按节点映射。王狼合体伤害和追踪者的连翻重斩、残影释放参数见 [效果顺序](../order.json)。

用 PowerShell 7 和自备的 Andre.SoulsFormats 读取同版动作包中的 a39 和 a318。生成的 a318 替换成员 5000318。

```powershell
pwsh -File authoring/wylder-chase.ps1 -Source a39.tae -Target a318.tae -SoulsFormatsDll Andre.SoulsFormats.dll -OutputFile chase.tae
```

## 潜在能力倾向与狼袭

天赋树 72 恢复手选倾向，按旧节点迁移方案。大狗嚼嚼嚼在执行者的倾向选项中。分类和权重见[倾向生成器](../latent/focus/)。

按[效果顺序](../order.json)应用狼袭和残影的攻击修正，再恢复爆发时的硬直。连翻重斩和狼袭的脚本片段及标记见[战斗修正](../combat/effects/attack-fixes.json)。对上一步生成的 `chase.tae` 执行下列命令，用输出替换成员 5000318。

```powershell
pwsh -File authoring/wylder-wolf.ps1 -Source chase.tae -SoulsFormatsDll Andre.SoulsFormats.dll -OutputFile wolf.tae
```

## 连翻重斩与深渊投掷

连翻重斩默认只算跳跃攻击，选了「【追踪者】技艺后的追击视为蓄力攻击」才同时算蓄力。六个只算跳跃的状态用动作 500060–500063、500070、500071，判定 6072–6075。深渊投掷的动作 a318_500050 以 1.25 倍速播放，241 个采样由 60 Hz 改为 75 Hz，动作期间改为霸体加 90% 减伤。对上一步生成的 `wolf.tae` 依次执行，用最后的输出替换成员 5000318。

```powershell
pwsh -File authoring/wylder-flip-jump.ps1 -Source wolf.tae -SoulsFormatsDll Andre.SoulsFormats.dll -OutputFile flip.tae
pwsh -File authoring/wylder-toss-tune.ps1 -Source flip.tae -SoulsFormatsDll Andre.SoulsFormats.dll -OutputFile toss.tae
```

行为图放到 `authoring/wylder-flip-jump/beh/in.hkx`，a318_500020 至 500022、500030、500031 五个片段放到同级 `anim/`，再运行 `py -3 authoring/wylder-flip-jump/scripts/beh.py`。脚本片段和状态编号见 `effects/wylder-flip-jump.json`、`effects/wylder-toss-tune.json`。Core 中按动作秒数写的时刻要和动作一起换。
