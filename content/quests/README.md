# 嘉豪之路、罪人和调律

## 任务与黑月大剑

底包要已有嘉豪任务、相应武器、右手剑气的来源行和 `FourHeroesWeaponsOnlyUpdate`。把同一阶段的参数、HKS、动作容器置于 `base/`。`scripts/rd.py` 直接从这里读文件，使用 [PortKit/PortRead](../../tools/EldenNR-PortKit/PortRead/) 和 WitchyBND 的 NR 参数定义。以下三份修改最终应用于同一个底包。

1. `py -3 scripts/params_v10.py` 读 `data/wave-rows.json` 的武器、奖励、行为和命中差值，补左手探针、光波与判定 9764、9765，写 `data/params-v10.json`。`donorRowId` 指向底包源行。`fmg` 按语言和成员列出文字处理。`append` 接在原文后，`removeFinalPeriod` 先去掉句末句号，`replaceTail` 保留首行并改写后文，`replace` 使用新句。原文自行从同版消息包读取。
2. `py -3 scripts/hks_v9.py` 定位 `base/action/script/c0000.hks` 中唯一的武器更新函数锚点，输出 `data/hks-bm-enchant.json`。在双持时分别维护左右手标记，供 TAE 的状态条件使用。
3. 用 [BinderMergeTool](../../tools/BinderMergeTool/) 从 `base/chr/c0000.anibnd.dcx` 提取 `a26.tae`、`a137.tae`、`a995.tae` 到 `tae-src/`。`py -3 scripts/tae_bm_v11.py` 用 `data/wave-frames.json` 的成员哈希、动作 ID 与首帧，调用 `wave_events.py`、[EldenNR-TaeEventDumpTool](../../tools/EldenNR-TaeEventDumpTool/) 和 [TaeExactEventEditTool](../../tools/TaeExactEventEditTool/) 生成 `assets/tae-v11/` 两个成员与 `data/tae-plan-v11.json`。双持跳斩把左手光波对齐到第 22 帧，以免落地截断。合入前对照输出中的哈希和事件差异。

## 罪人与调律

- `py -3 sinner/sinner_reg.py` 读取已含罪人标记的 `reg/t2/regulation.bin` 和 `sinner2/scratch/npc.json`（InspectParamRows 的 NpcParam 选定行，含死亡奖励字段）。输出 `reg/sinner-on-t2.json`，用参数 CLI 生成 60 个掉落副本。专属角色 600031014 单独走 AI 分支。
- `sinner/jiahao_override.lua` 仅包含自写 AI。用 [EldenNR-LuaAI](../../tools/EldenNR-LuaAI/) 合入自备的 029999 战斗目标，保留其余 NPC 逻辑。处决、后滚、钩索、跳跃和招呼依靠 1261260、1261261 与底包的空中绝招处理配合。入侵与任务计数见 [Core](../../native/RoguelikeCore/source/) 的 `SinnerInvasion.h`、`QuestSystem.h` 和 `QuestJiahaoPolicy.h`。
- `py -3 scripts/i18n_ntune.py` 在 `data/abyss_i18n.generated.h` 的副本中加入三个含数字的调律模板。若另放同结构的 `data/abyss_tables.py`，同步修改其英文、繁中与日文表。苦行的数量计算在 Core，显示规则见 [Abyss](../../native/Abyss/src/) 的 `relic_model.h`。

## 任务大师和多重咏唱

`master.json` 是任务大师的四语说明。任务权重由 Core 的 QuestCardOdds.h 计算。`multicast.json` 是复制弹的追踪字段。按[单项改动](../README.md)展开。

用 `py -3 multicast.py <改动前的参数文件> <新文件.json>` 可重算，需编译 PortKit 的 PortRead。计算使用 GameplayFixes 的 SpellShotTable.h 和 homing_sim.py 中的弹道模拟。
