# EldenNR-SkillPort

重定向外部技能动作并构建配套 TAE 和特效。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）、Python 3.11、NumPy、SciPy、Pillow、texture2ddecoder、PowerShell 7、Node 24、@cccode/fxr（Unlicense）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

skill.json、原作游戏和导出时间线、目标动作包、骨架与特效模板。先构建本目录两个工程和下文的读取工具。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./native/TaeSpeedSet/TaeSpeedSet.csproj -c Release
dotnet build ./native/TaeWarp/TaeWarp.csproj -c Release
python skillport.py --help
python vfx/vfxport.py --help
node vfx/vfx_build_fxr.mjs --help
```

## 准备素材

设置 RELINK_GAME 指向自己的游戏目录，UNITY_VIEWER 指向带 tools/relink_model.py、tools/relink_source.py 和 output/relink-characters 的 UnityAssetViewer 工作区。源动作需 actor.json、对应动作链和 seq_edit 时间线。NR_PACKAGES 指向本地目标包父目录，层叠输入按目标包和逆序提供层解析。

- 构建 ../EldenNR-VfxViewer/AssetReader、../HavokAnimationMirror/UnityAnimationImport、../TaeEventDump、../BinderMergeTool、../TpfMergeTool，准备 HKLib.CLI 的 NR 注册表。
- 在 data 放入自己的 Skeleton.hkx、a376_571103.hkx、DLC01.compendium 与 native-571103.json。动作入口为 `python skillport.py WORK source motion tae bnd`，配置文件位于 WORK/skill.json。
- 在 vfx/templates 准备 f000675886.fxr、s83280.flver、s34080_a.tpf、s83280_S[Magic_Dagger].matbin 和 S[A]_NoLight_add、S[A]_NoLight_al、S[A]_Soft_NoLight_add、S[A]_Soft_NoLight_al 四个 MATBIN。用 `python vfx/vfxport.py WORK inventory` 开始。
- 可选网页预览需另备 vfx/preview 下的 engine_sim.js、nr_families.js、nr_postprocess.js 以及 index.html 引用的 vendor 文件。源端对照截图需设置 NR_VIEWER_URL，录制另需 Playwright、Chromium 和 FFmpeg。未提供这些资源时只运行独立转换阶段。核验已有包可运行 `pwsh ./vfx/vfx_verify.ps1 -Work WORK -PackageRoot PACKAGE -BaseRoot BASE`。
