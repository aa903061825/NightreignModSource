# 天赋树、出击和转职

`data/hero_trees.json` 是十名角色实际使用的树定义，含分支、节点消耗、互斥选择、效果编号和卡片文字。`start-rows.json` 记录出击与转职差值和初始武器，`weapon-copies.json` 指定武器副本。`carry-slots.json`、`class-stats.json` 分别限制携带栏和冲突属性，`pick-order-t44.json`、`carry-order-v44.json` 固定旧选择的顺序，`schools_spec.json` 规定法术学派和信仰分组。`inflict-fix-rows.json` 只列需要纠正的异常累积字段。

## 生成树

1. 运行 `py -3 -m pip install numpy Pillow`。将 Noto Serif SC 的 `NotoSerifSC-Regular.ttf` 放进 `inputs/`。按 `scripts/tree/icon_pick.py` 的 `ATLASES` 准备 `inputs/vanilla-menu/{01_common_h-sblytbnd-dcx,dlc01}` 下的布局、`png/` 下的同名图集和 `port-icons/`。角色图标放 `art-icons/cut/`、`data/icons-extra/`、`data/icons-r66/cut/`。字体和全部图像自行取得。
2. 复用附带的树可直接运行 `py -3 scripts/tree/tree_gen.py`，得到 `out/yongye_tree.h`。`tree_v11_content.py` 定义节点和英雄信息，`tree_v11_gen.py` 排列分支并验证图标，`card_fit.py` 检查卡片宽度。生成的表由 [Abyss](../../native/Abyss/) 使用。
3. 如果需要从设计脚本重新编辑，先运行 `py -3 scripts/tree/trees.py`。它调用 `tree_ut.py`，覆盖上述树、出击行与武器复制方案，再执行第 2 步。另备 `inputs/EquipParamWeapon.jsonl`（每行 id 和 cells）、`inputs/hero-relic-lines.md`、`inputs/scripts/hero_trees_v12.json`（旧树原生绝招）、`inputs/data/` 下的 `nr-zhocn-item-fmg.json`、`skill-weapon-compat.json`、`r25-gear-view.json`、`r27-carry-icons.json`、`r34-relic-gear.json`，以及 `data/v32-gear.json`、`data/pots-v44.json`、`data/inv/hero-status{,-malenia}.json`。这些文件分别提供装备、兼容性、图标、遗物、壶和角色基准值。
4. 可选的 `py -3 scripts/tree/tree_remap.py` 将新头与自备的 `data/yongye_tree.t46-shipped.h` 和 `data/yongye_tree.t51-shipped.h` 按角色、同名节点次序对齐，输出 `out/yongye_tree_prev.h`。

## 出击与合并

- `py -3 expedition/heroes_reg.py` 读带前置遗物效果的 `reg/t4/regulation.bin`、上述出击方案和 `data/inv/{hero-status,sp-all,wep-all,prot-resident}.json`，输出 `reg/heroes-on-t4.json`。用 [参数 CLI](../../tools/Nightreign-Regulation-CLI/) 应用。转职按等级改 HeroStatus，节点标记、技能与攻击分别落在 SpEffect、Behavior 和 Bullet 等表。
- 合并已制作好的文件时，准备 `files.json` 数组，每项的 `rel` 是游戏内相对路径，`base269`、`tree`、`beta10` 分别指向共同祖先、天赋分支和接收端。`py -3 expedition/hks_merge.py` 使用 Git 三方合并，并叠加 `inputs/relic/c0000.hks`，输出 `hks/c0000.hks`。它要求接收端与脚本的哈希和三处冲突吻合。
- `py -3 expedition/bnd_merge.py` 调用 [BinderMergeTool](../../tools/BinderMergeTool/) 处理动作、图集、特效及消息容器。消息包预先用 `threewayaudit` 写 `bnd/audit/<相对路径中的斜杠换成双下划线>.json`。遇到同一 FMG 双方修改，由 `expedition/fmg3.ps1` 调用 SoulsFormats 逐条合入 `bnd/out/`。仪式台事件采用[遗物](../relics/)中的旗标 7434。

## 全知学派与全能信仰

两项选择各提升 12% 威力，不提高特定学派的掉落率。数据在 data/schools_spec.json 和十名角色的选项中。参数操作见 [all_schools.json](all_schools.json)。重算用 `py -3 all_schools.py <改动前的参数文件> <新目录> <NR字段定义目录>`，需先构建 InspectParamRows。
