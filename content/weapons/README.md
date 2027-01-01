# 武器、战技与质变

按 [PortKit](../../tools/EldenNR-PortKit/) 的说明准备 NR 底包、ER 与 ERR 来源、PortRead、参数定义、模型、动作、特效和音频。使用自备的同版文件。各组相互独立，Python 用 `py -3 -X utf8` 执行。涉及动作或特效时还需 [BinderMergeTool](../../tools/BinderMergeTool/)、[ComponentReplay 适配器](../../tools/EldenNR-ComponentReplay/)、[FxrAdapter](../../tools/EldenNR-FxrAdapter/) 和 CCCode-FXR。

## 武器与战技

`melee/batch.json` 给出五把近战武器的来源 ID、目标池、模板、稀有度和路由候选。底包放在 `melee/base/`，ERR 来源放在 `melee/inputs/err/`，图标来源的 `root` 也需指向同一目录。在本页目录用 `py -3 ../../tools/EldenNR-PortKit/weaponport/wp.py melee init,survey,physical` 生成有效文件清单、事件和动作转换计划。根据自己的空位准备编号映射后，再按工具说明执行 plan、params、fxr、actions、runtime 和 text 等阶段。

十一种战技在 `arts/` 下操作。底包已有对应武器、调香瓶、战技池及分派函数，a116 和 AddDamageIndex 需可用。`batch.json` 给出前缀和编号池，`ranges.json` 指定每张表、FXR 与音频的编号范围。`base/` 放有效文件，`query/` 按 `nr-表名.json`、`er-表名.json`、`err-表名.json` 放 PortRead 导出的 BehaviorParam_PC、AtkParam_Pc、Bullet 和接收端武器、战技表。另备 `base-cmsg-full.json` 行为图、`source/var-consumers.json` 变量分析、`source/base-item.json` 简中 FMG、`source/eff-anibnd-members.json` 成员清单。

1. `build_plan.py` 读取动作与判定占用，生成 `design.json`、`variables.json`、`cost-overrides.json`。七种沿用 ER 数值，四种按 ERR 的攻耗比例换算。
2. `produce_params_and_fxr.py` 读设计和来源表，重排判定、弹幕、特效、绑定武器与掉落，输出 `parameters/regulation.bin`、`param-replay-rows.json`、`fxr/` 和编号映射。使用 [参数 CLI](../../tools/Nightreign-Regulation-CLI/)。
3. `produce_actions_and_audio.py` 按映射用 TaeMergeTool、EldenNR-TaeSourceAdapter 和 PortKit 转码 HKX，写 `actions/a116.tae`、`actions/carriers.json` 和音频改动。`produce_runtime_and_text.py` 用 EldenNR-HavokExactCmsgRouteTool、HksSemanticAdapter 及自备的可读来源 HKS，写 `runtime/` 的行为与脚本配方及 `text-ops.json`。
4. `assemble_and_build.py` 汇总 `effects.json`，列出每份局部改动及本地载荷位置。其余步骤根据自己的底包逐项应用。

`affinity/build_affinity.py` 单独读取战技改动后的 `affinity/regulation.bin` 及自备的 `carriers.json`。后者包含 `sourceSha256`、按载体 ID 索引的 `carriers`（每项依次为载体 ID、武器、战技表、配置号、特殊标志）和按武器索引的 `exclusions` 位掩码。脚本对比掉落引用、变质属性与命中效果，写 `out/plan.json`、`masks.json`、`profiles.json` 和未处理项。仅涉及表增量，基础 DLL 由使用者自备。

## 龙王岩剑红雷

进入 `lightning/`。`base/` 应有 `CHDFCragbladeTick`、原形态转换和雷击来源行。`ranges.json` 是四类行的起点。`captions.json` 给出简中说明。

1. 从 `base/sfx/sfxbnd_c0000.ffxbnd.dcx` 导出 `inventory/members-c0000.json`，提取 645110、645111 的 FXR 与 ffxreslist 至 `original/`。`node red_dim.mjs` 生成亮度 60% 的私有 42664000、42664001 与 `fxr-delta.json`。
2. 从简中 item_dlc01 导出包含 1026 的 `item-inventory.json`。`py -3 red_prepare.py` 用 HksSemanticAdapter、参数 CLI 和 `red_tick.lua.in`，生成 `trajectories.json`、`parameters/regulation.bin`、`idmap.json` 与 `effects.json`。48 个落点分布在环形区域内，化身第 58 帧后启动持续 9 秒的雷暴。
3. 安装 `lupa` 后执行 `py -3 red_lua.py`，以底包 HKS 和生成的函数测试本机、队友、死亡、刷新及每秒 30 或 60 帧的调度。

## 亵渎圣剑

进入 `blade/`。`inputs.py` 约定底包 `base/`、导出 `data/`、结果 `out/`。`ids.py` 定义编号和特效映射。底包须有 3140000 武器系列、战技 1014、吸血行 1565、血量成长模板 8988200 至 8988299 及点火标记模板 8972161。

1. 用 PortRead 将 EquipParamWeapon、SpEffectParam、BehaviorParam_PC、AttachEffectParam、Bullet、AtkParam_Pc 导为 `data/rows.json`，根为 params、内含 rows 和 cells。将底包动作占用的判定号数组存为 `data/judges.json`。从动作包提取 25、27、37、270、271、687、814 七组到 `data/<组号>/`，各带 BinderMergeTool 的 `report.json`。执行 `pwsh -File tae.ps1`，生成 `out/assets/` 的 TAE 和 `actions.json`、`timings.json`。
2. 将常用效果容器的按文件名索引的成员清单存为 `data/sfxbnd_commoneffects.json`，七对特效和资源表放在同名目录。`py -3 scale.py` 调用 Clone-ScaledFXR 和 `nested.mjs`，把火焰放大到 125%，将怨魂缩至 60%，重连子特效，写 `assets/`。
3. 从简中 item_dlc01 准备 `data/fmgs.json`（成员名到 ID、FullName）和 `data/text.json`（成员名到修改前原文）。`py -3 make.py` 调用 `params.py` 生成击杀成长、点火、战技与独立吸血。蓄满和防反两条追加火焰链各 14 段，命中恢复 3% 最大血量加 45。输出 `out/param-plan.json` 与含参数、动作、特效和文字的 `out/effects.json`。

## 常驻加成图标

`passive_icons.json` 只去掉反复施加的 13 行短效子效果图标，按[单项改动](../README.md)展开。

## 动作事件

在 [weapon-master-link](authoring/weapon-master-link/) 中，`py -3 events.py` 将动作、起止帧和事件类型展开成 `plan.tsv`。先构建 [TaeEventDump](../../tools/TaeEventDump/)，再用 `pwsh -File tae.ps1 -SourcePath 路径 -Apply` 处理自备的 c0000.anibnd.dcx，输出在 `out/`。

[gladius-charge-lost](authoring/gladius-charge-lost/) 需要原始 a267.tae 和对应的事件 JSON。在该目录运行 `py -3 tae_edit.py 导出文件.json`，用 [精确事件编辑器](../../tools/TaeExactEventEditTool/) 应用生成的 `tae-work/plan.json`。

[rellana-gladius-charge](authoring/rellana-gladius-charge/) 处理蕾拉娜双剑的战技连段，并让连翻重斩带上蕾拉娜双剑的蓄力爆炸。输入是同版动作包中的 a630 和按[追踪者动作](../talents/)处理过的 a318，输出替换成员 5000630 和 5000318。参数与脚本片段见 `effects/rellana-gladius-charge.json`。

```powershell
pwsh -File authoring/rellana-gladius-charge/tae.ps1 -Blade a630.tae -Leap a318.tae -SoulsFormatsDll Andre.SoulsFormats.dll -OutputDirectory out
```

## 猎龙大盾和武器音效

[WeaponActions](authoring/WeaponActions/) 使用 .NET 8、SoulsFormats 和 HKLib。许可与依赖见[工具说明](../../tools/README.md)。`Lib` 指向 SoulsFormats 及其依赖目录，`HK` 指向 HKLib、HKLib.Reflection、HKLib.Serialization 和 `Res` 注册表所在目录，需包含默认表和 Nightreign 表。

从自己的 `c0000.anibnd.dcx` 提取 a284 和 a116，从 `c0000.behbnd.dcx` 提取成员 7000500。在本页目录执行后，用输出分别替换原成员。

```powershell
dotnet build authoring/WeaponActions -c Release "-p:Lib=$env:SF_DIR" "-p:HK=$env:HK_DIR"
$editor = "authoring/WeaponActions/bin/Release/net8.0/WeaponActions.dll"
dotnet $editor plunge a284.tae plunge.tae
dotnet $editor torch a116.tae torch.tae
dotnet $editor shield c0000.hkx shield.hkx
```

前两项补上太刀下落挥刀声并修正灵火火把的追击音号。第三项让大盾的六条剪辑指向 `a996_001140`。用 `py -3 authoring/needle_voices.py cs_main.bnk limited.bnk` 将贯刺针五层音效各限制为两路。输入需匹配原有容器和并发设置。
