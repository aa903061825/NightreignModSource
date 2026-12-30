# 深渊参数与事件

参数和事件生成器与读取这些表的代码放在同一处。以下四步的工具均在 [native/Abyss/tools](../../native/Abyss/tools/)，运行参数和依赖见 [Abyss](../../native/Abyss/)。部分代码与图标改编自『漫步深渊』，经原作者授权。

1. 先从同版底包的参数导出生成 `manifest.json` 和逐表数据。`phase2_common.py` 负责读取原表。`generate_phase2_params.py` 结合技能和事件编号范围、难度模型、字段方向与变异限制，生成 `phase2a-ids.json`、`param-apply.json`、运行模型与事件配置。用 [Nightreign-Regulation-CLI](../../tools/Nightreign-Regulation-CLI/) 生成并回读参数副本。
2. `generate_phase2_events.py` 读第一阶段旗标、上一步的 ID 和模型及 DarkScript3 的 `nr-common.emedf.json`，生成事件合并描述与消费者检查。用 `emevd_tool` 在自备的 `common.emevd.dcx` 上追加并回读。需要 .NET 8、支持黑夜君临的 SoulsFormats 和游戏的 Oodle。
3. `generate_phase2_runtime.py` 读取参数回读、事件和模型，写运行时表与内容校验信息。核对表里的行号和旗标与前两步一致。
4. 按需追加奖励。`build_choice_reward_content.py` 读取已有参数和事件定义，生成红色选项奖励及改动清单。`build_golden_seed_content.py` 读取物品底表和语言包，生成黄金种子物品、FMG 与对应头文件。`build_thunder_content.py` 根据现有参数、事件和可用编号生成天雷效果与事件配置。每个分支从已具备其前置效果的底包开始。

游戏原表、原事件、菜单图和素材须自行准备。分层成长和本局写表见 [永夜](../night/)。

## 等级徽章和投掷提示

在本目录运行。需要 Python 3.11、Pillow、NumPy、ispc_texcomp、.NET 8、[SoulsFormats 及其依赖](../../tools/README.md)和自备的 Oodle。`SF_DIR` 指向 SoulsFormats.dll 所在目录。

徽章原图为 2048×2688 的透明 PNG，按 30 至 73 级从左到右排列。每行六格，间距 336 像素，每格左上角取 330×330。`menu` 下的高、低分辨率 `01_common` 文件需已有 `SB_Shenyuan_r3` 图集。脚本追加新图集并核对旧成员。

```powershell
py -3 badges.py badges.png badges.dds
dotnet build BadgeAtlas -c Release "-p:Lib=$env:SF_DIR"
dotnet BadgeAtlas/bin/Release/net8.0/BadgeAtlas.dll menu badges.dds $env:NR_OODLE_DLL out/menu
```

用 `py -3 toss_keys.py base.pak icons out.pak` 向自备的 AWPK 资源包追加投掷提示图标。`icons` 需含 `KG_XboxSeries_R1.png` 和 `KG_PS5_R1.png`。使用新包时将其命名为 `abyss_ui.pak`。
