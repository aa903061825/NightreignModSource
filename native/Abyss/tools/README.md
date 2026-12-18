# 深渊资源与效果生成工具

下列命令在 Abyss 根目录执行。编译 DLL 无需先运行这些脚本。

## 界面资源

- 图形界面运行时从 DLL 同目录读取 `abyss_ui.pak` 和 `fonts/NotoSerifSC-{Regular,SemiBold}.ttf`。可先放到构建目录的 `runtime-assets/` 再构建。缺少 `belurat_cull.bin` 时会跳过塔之镇的额外遮挡剔除。
- 基础资源包用下方命令生成。需要 Pillow、NumPy、WitchyBND 和 texconv。按 `paths.example.ini` 配置 `paths.ini`，把自己的 `01_common_h.tpf.dcx` 和 `01_common_h.sblytbnd.dcx` 放到 `vanilla/menu/`。输出为 `assets/abyss_ui.pak`。扩展界面的图层、标题、其他图标和字体需自行提供，基础包只含脚本列出的元素。
- `tools/build_phase1_assets.py` 可用 `--author-pak`、`--work` 和可选的 `--approved-ui` 合成图层并校验字体。原始字体放 `assets/fonts/`。`tools/build_ui_assets.ps1` 为指定的 79 图层底包追加 1920×1080 标题，需传入 `-BasePak` 和 `-AuthoredType`。`tools/Append-ApprovedModeEntry.ps1` 用 `-EntryImage` 指定 457×68 的入口 PNG，用 `-SourcePak` 指定底包，输出到新的 `-OutputRoot` 目录。

```powershell
py -3 tools/import_abyss_icon.py
py -3 tools/import_rank_icons.py assets/src/rank_levels_art.webp assets/src/rank_walker_art.webp
py -3 tools/build_assets.py
```

## 参数与事件

两个 C# 工程需要 .NET 8 SDK。自备 [SoulsFormatsNEXT](https://github.com/soulsmods/SoulsFormatsNEXT) 的 .NET 8 构建及其依赖，需支持 Nightreign 的 RegulationDecryptor。设置 `ABYSS_SOULSFORMATS` 为 SoulsFormats.dll 的完整路径，`ABYSS_GAME` 为含 Oodle 的 Game 目录。

```powershell
dotnet build tools/emevd_tool -c Release "-p:SoulsFormatsDll=$env:ABYSS_SOULSFORMATS"
dotnet build tools/phase2_param_tool -c Release "-p:SoulsFormatsDll=$env:ABYSS_SOULSFORMATS"
```

- PARAM 导出器的四个参数依次为本地 regulation.bin、NR Defs 目录、新输出目录和逗号分隔的表名。处理压缩数据时把自备的 `oo2core_9_win64.dll` 放到工具输出目录。
- `generate_phase2_params.py` 处理 18 选项的历史模型，读取 `--work` 下的 raw-base、run-model.json 和编号分配报告。`verify_phase2_params.py` 核对写回结果，`generate_phase2_runtime.py` 通过 `--output-header` 输出运行表。旧版双输入模式另读 previous、A/input 和 B/input，A/input.json 和 B/input.json 分别指定 regulationSha256。
- `generate_phase2_events.py` 使用工作目录的同级 phase1 的旗标分配与 common 合并结果，以及当前目录的 phase2a-ids.json、run-model.json。`Build-Events.ps1 -WorkRoot <目录> -Phase phase2` 依据 event-config.json 追加事件。`--verify` 可复核输出。
- `build_choice_reward_content.py`、`build_golden_seed_content.py`、`build_thunder_content.py` 分别生成奖励候选、黄金种子与天雷。使用独立的可写数据副本和已核对的编号报告。后两项从 `--reservations` 读取含 status、committed 和 results 的 JSON。所需 requestId 和区间见各脚本。黄金种子会更新 `--content` 下的 delta，`--target` 应指向展开的游戏数据根目录。
- 外部工具路径可用 `ABYSS_REGULATION_CLI`、`ABYSS_DEFS`、`ABYSS_EMEDF` 分别指定 nr-regulation.exe、NR Defs 和 DarkScript3 的 nr-common.emedf.json。离线分析和数字图标工具另用 pefile、Capstone、SciPy。迁移脚本针对原始版本，须在独立工作副本上使用。现有 DLL 使用随附的生成头，无需执行这些历史生成步骤。
