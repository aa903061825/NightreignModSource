# 地形、塔之镇与夜王

三项可独立使用。均需同版底包和匹配的工具定义。

## 地形重铸

复制 [TerrainFavor](../../native/TerrainFavor/) 的 `TerrainCatalog.generated.h` 和 `AffixTiers.generated.h` 到 `terrain/`，保留原有金色词条池。用 [InspectParamRows](../../tools/InspectParamRows/) 与 WitchyBND 的 NR Defs 读带新增武器的参数副本。

1. `py -3 terrain/gen_catalog.py <regulation.bin>` 从 EquipParamWeapon 和 AttachEffectParam 推导武器类型掩码与保留槽，改写目录头，输出 `catalog-evidence.json`。
2. `py -3 terrain/gen_curses.py <同一文件>` 排除有升阶关系的负面行，检查金色池和保留槽无冲突，写 `AffixCurses.generated.h`。

## 塔之镇

改编自 **Belurat Tower Settlement**（Nexus 979），经原作者许可。使用者另备原 MOD 和 MMV 对应版本的地图、参数与小据点 CSV。

1. 进入 `belurat/`，把来源参数放在 `src/Belurat_Tower_Settlement_v0.1.13_prerelease/regulation.bin`。用 [参数 CLI](../../tools/Nightreign-Regulation-CLI/) 将来源与同版原版做含字段的 audit，保存 `analysis/regulation-audit-vs-vanilla.json`。从接收端导出 `analysis/params/ours-<表名>.json`，涉及 LotResultPlayAreaParam、LotResultMapPatternFlag、MapPatternSet、LotBaseMapPatternFlag 和 WorldMapPointParam。
2. `py -3 make_lottery_plan.py <小据点CSV>` 重排图案与抽签编号，在 `plan/` 写出 `ops-lottery.json`、`pattern-map.json`、`cells-worldmap.json`、`smallbase-append.csv` 和摘要。
3. `py -3 make_regulation_ops.py <接收端regulation.bin>` 汇总为 `plan/ops-all.json` 和行号清单。护符冲突迁至 9900100，并更新宝箱引用。用参数 CLI 应用，再以 [PatchParamCells](../../tools/PatchParamCells/) 处理地图点，将 CSV 增量并入自己的小据点表。地图文件须自行整合。

## 夜王入场

`arena/edits/` 下五个文本只记录输入哈希、事件号和插入下标。自备匹配的 common_func、m16_00、m16_10、m18_00、m19_00 事件文件，按完整文件名放进 `arena/before/event/`。准备 [EmevdThreeWay](../../tools/EldenNR-FiveHero-ComponentKit/EmevdThreeWay/) 的 SoulsFormats、Oodle 及 `../../tools/DarkScript3/DarkScript3/Resources/nr-common.emedf.json`。

运行 `pwsh -File arena/replay.ps1`，在存活判定前等待有人进场的旗标 7510，避免未进场即结算。脚本调整参数绑定，写 `arena/after/event/`，并在 `delta/` 和 `decoded/` 输出局部对照。输入哈希不同应先检查目标事件和指令位置。

## 塔之镇连接

[trim](belurat/trim/) 的 .NET 10 工具检查并去掉镇内四块地图之间的 480 个连接碰撞，保留通往地下的两个连接。自备含 map/mapstudio 和 event 的改动前资源目录及 Smithbox 2.2.4 的 win-x64 目录。程序检查引用、写出地图、回读并按原顺序还原后比对原字节。Belurat Tower Settlement（Nexus Mods 979）经原作者许可。

```powershell
dotnet build belurat/trim/Inspect.csproj -c Release "-p:Lib=$env:SMITHBOX_BIN"
dotnet belurat/trim/bin/Release/net10.0/Inspect.dll $env:NR_OVERLAY $env:MAP_OUT $env:SMITHBOX_BIN
```

## 塔之镇地图调整

[authoring](authoring/) 的四个项目使用 .NET 10。先构建 [地图编辑工具](../../tools/EldenNR-MapEnemyPlacementTool/)，也可用 `-p:MapToolsDir=目录` 指向包含 Andre.SoulsFormats 和 Oodle 的依赖目录。分别在子目录执行 `dotnet build -c Release`。地图来自 Belurat Tower Settlement（Nexus Mods 979），经原作者许可。

| 目录 | 用途与本地输入 |
| --- | --- |
| `belurat-approach` | 用 `msbtool msbedit msb-ops.tsv 输入目录 输出目录` 调整商人和毒池水面碰撞。 |
| `belurat-shadowlod-assetcost` | `Town` 读取地图目录和 `rows.txt` 中的绘制行号，检查面组和阴影层级。 |
| `tower-void` | `Separate` 从 `out5` 和 `build6/head` 的地图生成分离后的模型及检查结果。 |
| `belurat-jar-wedge` | `Small` 读取 `head` 下的地图。另备 HKLib.CLI 及其 Res 目录，用 `-p:HkDir=目录` 指定。`py -3 final.py` 读取碰撞三角形、部件表和上下两层刚体列表，生成裁剪清单。需 NumPy。 |

运行时的近景切换见 [BeluratFarLoad](../../native/BeluratFarLoad/)。
