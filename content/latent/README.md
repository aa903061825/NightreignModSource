# 隐士潜在能力与多组改动的合并

血星的盟誓在绝招后的攻击窗口发射血星，卡利亚的盟誓用动作判定释放剑波，百智的盟誓监听法杖与圣印记的交替施法，元素超载在起手时发出探针。收集计数、元素与追踪判定还需 [Core](../../native/RoguelikeCore/source/) 和 [GameplayFixes](../../native/GameplayFixes/) 的配合。

## 制作顺序

1. 准备已含相应角色树、装备和施法前置行的 2.8.1 底包。`py -3 reg/build_reg.py` 读 `base/regulation.bin`，通过 [PortKit](../../tools/EldenNR-PortKit/) 与 [参数 CLI](../../tools/Nightreign-Regulation-CLI/) 生成 `reg/operations.json`、`overlay/regulation.bin`、`out/RecluseLatentPartners.gen.h` 和回读。`py -3 reg/build_markers.py` 单独生成 `metadata/marker-definitions.json`，列出谁产生和读取标记。
2. `py -3 hks/build_hks.py` 把 `hks/recluse_latent_module.lua` 与施法、绝招钩子加入 `base/action/script/c0000.hks`，按第 1 步的操作表检查编号，写 `overlay/action/script/c0000.hks`。在 [LuaAI](../../tools/EldenNR-LuaAI/) 的 bin 下自备 luac50.exe。在 `hks/` 内用 Lua 5.0 执行 `test_hks_module.lua` 可单测血星触发和冷却。
3. 从 `base/chr/c0000.anibnd.dcx` 生成 `tae/anibnd-members.json`（[BinderMergeTool](../../tools/BinderMergeTool/) 的 memberlist）及 `tae/all-tae.json`（[TaeEventDump](../../tools/TaeEventDump/) 的 documents 和原始事件字节）。`py -3 tae/build_tae.py` 调用 `tcache.py`、`carian_targets.py` 筛动作与命中窗口，用 [TaeExactEventEditTool](../../tools/TaeExactEventEditTool/) 插入剑波、挥击标记和引雷探针，写 `tae/plan.json` 与 `overlay/chr/c0000.anibnd.dcx`。
4. `node vfx/build_fxrs.mjs` 读 `vfx/raw/` 内同版的 FXR 和 ffxreslist，按脚本列出的 ID 组合、缩放，并以 [FxrAdapter](../../tools/EldenNR-FxrAdapter/) 和外部 CCCode-FXR 写入 `sfx/payload/`。按 manifest 将效果及其资源表一起放回特效容器。
5. 在已包含以上能力的副本上，`py -3 fixes/reg_edits.py` 通过 `fixes/head.py` 读 `fixes/base/regulation.bin`，输出 `data/reg-edits.json`，将 9795001 的魔力攻击从 70 调到 85。`py -3 fixes/edit_core.py` 读 `data/RecluseLatent.h.base`，写 `out/RecluseLatent.h`，让魔女之路只在圆桌重置。

## 合并实例

这组脚本用于另一阶段。进入 `merge/`，用带上述能力的同版底包作为 `before/`，保留各分支独立改过的容器。脚本中的哈希、成员集合和行数都是这次合并的校验条件。

- `py -3 patch_params.py` 读取 `data/{recluse,core,drops}.json` 中十项带旧值的字段改动，然后按 `branch.json` 复制 8 行、修改 33 格，再按 `moves.json` 写入 402 行的动作和行为分类。使用 [CrossCopyParamRow](../../tools/CrossCopyParamRow/) 和 PatchParamCells，按参数 CLI 的 348 字节 Bullet 定义写 `stage/regulation.bin`。`py -3 v2_anibnd.py` 从 `inputs/{wpn-a,wpn-b,executor,map}/chr/` 的动作包挑选成员，经哈希检查合入 `stage/chr/c0000.anibnd.dcx`。
- `py -3 v4_graph_canon.py <文件A> <文件B>` 用 `graph_reader.py`、BinderMergeTool 和 PortKit 读取 HKX 或两棵含行为容器的目录，按引用关系比较图并打印结果。
- 自行合好其余分支，得到 `after/`。用参数 CLI 比对 `before/` 与 `after/` 的参数，写 `data/audit.json`。`py -3 param_rows.py` 重排两个攻击编号和四个引用，生成 `param-rows.json`。`py -3 hks.py` 通过 [HksSemanticAdapter](../../tools/HksSemanticAdapter/) 与 [文本适配器](../../tools/EldenNR-ComponentReplay/) 生成 `hks-changes.json` 和回放的 HKS，检查重复应用。
- `py -3 extract.py` 检查 `FILES` 所列动作、行为、AI、武器部件及事件。BinderMergeTool 比对成员，`event_diff.ps1` 通过 EmevdThreeWay 的 SoulsFormats 对照单个事件。`member-changes.json` 和 `event-changes.json` 给出需从本地 `after/` 取用的 ID 与哈希。

## 卡片、事件与特效

- [血星的盟誓](bloodstar/) 新增四档升级，发射延后 0.2 秒。先应用原有隐士 HKS，再执行[单项改动](../README.md)中的示例。
- `card_strength.json` 调整潜在能力，接着用 `brand.json` 把两张烙印还原到 +3、+6、+9。运行 `py -3 card_stats.py` 核对倍率与点数。
- `hp_skill.json` 按血量上限提高技艺伤害，含四表和八个掉落池的操作。运行 `py -3 hp_skill.py` 核对，实际倍率见 Core 的 HpSkill.inc。
- `pwsh -File repeat/generate.ps1 -Source <common.emevd.dcx> -WorkRoot <新目录>` 把五类可叠加能力的清理合并到一个事件。需要已含旧逻辑的脚本、InspectParamRows 的 Release 构建和自备的 `tools/deps/oo2core_9_win64.dll`。
- [塞巴斯蒂安](sebastian/) 使用独立的动作与激光，不改野外敌人的效果。

[effects](effects/) 含盟誓、连发、回响和跳跃能力的参数与文本。[authoring](authoring/) 含动作、行为和特效脚本。卡池抽取见 [AbilityDeck.h](../../native/RoguelikeCore/source/AbilityDeck.h) 与 [DeckDraw.inc](../../native/RoguelikeCore/source/DeckDraw.inc)。

[卡池生成器](deck/) 从本地球池和道具表生成核心与界面共用的可选卡目录。

## 跳跃与卡片

按 [效果顺序](../order.json) 应用跳跃权重、精力图标、卡片图标、黑骑士的盟誓和死骑士的巡游。黑骑士的盟誓涉及同号池行，保留来源选择条件和插入顺序。脚本片段用于 `c0000.hks`。更新后从本地参数[重建卡池](deck/)。

用 PowerShell 7 和自备的 Andre.SoulsFormats 分别读取同版动作包中的 a39 和 a319。生成的 a319 替换成员 5000319。

```powershell
pwsh -File authoring/deathknight-leap.ps1 -Source a39.tae -Target a319.tae -SoulsFormatsDll Andre.SoulsFormats.dll -OutputFile leap.tae
```
