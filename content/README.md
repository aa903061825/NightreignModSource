# 效果生成脚本

各目录记录一组局部改动。它们分别以已含前置效果的不同底包为起点。先选效果，再按该目录的说明准备输入。各系统的旧配方按本页和子目录说明使用。后续改动按 [order.json](order.json) 排列。

| 系统 | 目录 | 主要内容 |
| --- | --- | --- |
| 战斗 | [combat](combat/) | 异常免疫、触发间隔和额外效果削韧。 |
| 深渊参数与事件 | [abyss](abyss/) | 从模型和编号生成难度参数、事件、选项奖励及运行时表。 |
| 永夜层数、成长与诅咒 | [night](night/) | 追踪分层成长，区分出击模式，给装备掉落指定诅咒。 |
| 天赋树、出击和转职 | [talents](talents/) | 把十名角色的节点、装备和转职选择映射到头文件和参数行。 |
| 遗物、效果与商店 | [relics](relics/) | 将品阶与叠加规则展开为实际效果行、商品和对话事件。 |
| 任务、罪人和调律 | [quests](quests/) | 嘉豪之路、黑月双波、入侵者 AI 及调律数字模板。 |
| 地形、地图与夜王 | [maps](maps/) | 地形重铸、塔之镇抽签和进入夜王场地的事件条件。 |
| 掉落池 | [drops](drops/) | 给指定能力池补入遗漏卡片，保留条件和权重。 |
| 角色与潜在能力 | [latent](latent/) | 隐士能力的参数、动作、脚本和特效，以及多组改动的合并。 |
| 法术、祷告与消耗品 | [err](err/) | 迁移 ERR 的法术链、大壶、油脂和学者强化效果。 |
| 武器、战技与质变 | [weapons](weapons/) | 武器批次、十一种战技、质变映射、红雷与亵渎圣剑。 |
| 外部动作与特效 | [external](external/) | 用动作片段、时间点和特效定义演示外部技能适配。 |

## 单项改动

`prepare_effect.py` 读取下列各页列出的效果 JSON，在新目录生成所需步骤的输入。以血星的盟誓为例，先按[工具说明](../tools/)构建参数 CLI、PatchParamCells，准备当前阶段的参数文件、NR 字段定义和角色脚本。

```powershell
py -3 prepare_effect.py latent/bloodstar/effect.json out --base $env:REGULATION --defs $env:NR_DEFS --hks $env:NR_HKS
nr-regulation apply --input $env:REGULATION --config out/rows.json --schema-dir $env:NR_DEFS --output out/rows.bin --report out/rows-report.json
../tools/PatchParamCells/bin/Release/net8.0/PatchParamCells.exe out/cells.json out/cells-report.json
```

- 仅添加或替换行时用 `--base`，执行 rows 步。仅改字段时用 `--base` 和 `--defs`，执行 cells 步。两步都有时，cells 读取 rows 的输出。输入必须与来源行、选择条件、预期旧值匹配。
- `--hks` 用于血星的盟誓。脚本用 [HksSemanticAdapter](../tools/HksSemanticAdapter/) 校验并写出 c0000.hks，需安装 lupa。
- `messages.json` 给出各语言的容器、成员、行号和新文本，`names.json` 给出行名变更，`pool.json` 给出要从本地表复制的行。它们是后续编辑的输入，不自动写入游戏。

## 使用约定

- 在仓库副本中工作，保留与 [tools](../tools/) 和 [native](../native/) 的相对位置。各页命令从该页所在目录执行。Windows 下用 Python 3.12 以上版本（可用 `py -3 -X utf8`）、PowerShell 7.4+、Node.js 22+。涉及 .NET 工具时先按各工具说明编译 Release 版并准备相应的 schema、SoulsFormats 和 Oodle。
- 由使用者从自己的同版文件导出输入。`base/` 表示该步骤前的有效文件树，保留 `regulation.bin`、`chr/`、`action/` 等相对路径。导出表需保留字段名、重复 ID 的次序和对应编号。`rows[].fields`、`rows[].cells` 和 `params[表名].rows` 是不同工具的格式，不可互换。
- 先在空白工作副本中运行。少数补丁直接改写目标文件，脚本生成的临时文件、材料和导出表仅供本地使用。编号、断言和哈希对应各自的输入，换底须重新核对冲突、字段和引用。
- `operations` 配置供 `Nightreign-Regulation-CLI` 的 `apply` 使用。`PARAM_ROWS`、`FMG_ROWS`、`HKS_FUNCTIONS` 等记录描述逐行或逐函数修改，可对照工具目录下的适配器应用。`effects.json` 是各例的局部改动清单。游戏内 Binder 成员名中的虚拟盘符属于格式的一部分。

本目录自写代码采用根目录 MIT 许可。外部工具、游戏及其他 MOD 归各自权利人所有，依赖与许可见工具说明。部分代码与图标改编自『漫步深渊』，经原作者授权。塔之镇署名见 [地图说明](maps/)。

## 效果增量

[order.json](order.json) 按修改顺序列出各系统的 `effects/` 文件。同一编号可多次修改。查撞号时先搜行号和函数名，再按顺序核对后续改动。

在本目录用 Python 3.11 以上版本运行。下面两条命令分别展开一组改动和整个列表，各自使用新的输出目录。

```powershell
py -3 expand.py latent/effects/oath-cards.json out/oath
py -3 expand.py order.json out/all --marker inputs/marker.json
```

- `params` 保留表名、行号、同号行次序、复制来源和字段差值。`copy`、`sourceOccurrence` 和 `sourceMatch` 指向本地源行。`set` 覆盖字段。`remove` 的完整选择条件由 `selectorSha256` 校验，使用 `expand.digest` 对本地选择条件计算摘要。武器切换标记另需本地 PortKit 标记模板，传入字段字典或带 `reference.cells` 的配置。
- `text` 每条按语言文件、行号、出现次序、内容和成员编号排列。相同内容合并成员列表。
- `hks` 只记录改动。给 `expand.edit_script` 传入原函数或调用片段和一条改动，核对摘要后应用。`insert`、`append` 和 `global` 分别记录插入函数、尾部单元和全局量。源片段按 LF 计算摘要。
- `events` 在本地事件上更新指令和参数，使用 `expand.edit_event`。`actions` 列出受影响的 TAE 成员和动作编号，具体编辑见各系统的 `authoring/`。`names` 是行为名称，`icons` 是图集键。

`expand.py` 输出便于检查和继续编辑的 JSON。需自备对应阶段的参数、事件、脚本、动作和资源。改动中的来源编号和成员名不附带整行或完整资源。

## 动作与特效

在每个效果目录运行脚本。`scripts/tae_plan.py` 从自备的动作数据生成编辑计划，`tae_build.ps1` 写入动作，`beh.py` 或 `route.py` 追加行为路由。用 `py -3`、PowerShell 7 和 [HavokGraphMergeTool](../tools/HavokGraphMergeTool/) 的 Release 构建。需要时提供 NumPy 和 `tools/deps/` 下的 `HavokTypeRegistry20180100_Nightreign.xml`、`TAE.Template.ERNR.xml`，设置 `NR_SOULS_DLL`、`NR_OODLE_DLL` 指向自己的 Andre.SoulsFormats 和 Oodle。

FXR 脚本使用 Node.js 24。将 CCCode FXR 的构建放在 `tools/deps/CCCode-FXR/dist/fxr.js`，原效果、图集和选择文件按各脚本的本地路径准备。脚本引用的源效果与贴图由使用者提供。依赖许可见 [工具说明](../tools/README.md)。
