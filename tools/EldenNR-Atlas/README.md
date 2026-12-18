# 地图与角色导出器

读取地图、放置对象、敌人属性、角色模型和动画，输出本地场景索引、JSON 和 glTF 数据。这里只包含命令行导出器。

在 Windows x64 安装 .NET 10 SDK 和 Windows Desktop Runtime，按[工具依赖表](../README.md)准备 Smithbox 2.2.4 完整源码、HKLib、SoulsFormats 和 FbxImporter。先以 Release 构建 [AssetReader](../EldenNR-VfxViewer/) 和 [地图工具](../EldenNR-MapEnemyPlacementTool/)。`Smith` 默认指向参数 CLI 的 `upstream/Smithbox/src`，也可以指定 Smithbox 源码的 src 目录。

```powershell
dotnet build Exporter/Exporter.csproj -c Release "-p:Smith=$env:SMITHBOX_SRC"
$exe = "./Exporter/bin/Release/net10.0-windows/Exporter.exe"
& $exe index --game $env:NR_GAME --overlay $env:NR_OVERLAY --cache $env:ATLAS_CACHE
& $exe scene m19_00_00_00 --game $env:NR_GAME --overlay $env:NR_OVERLAY --cache $env:ATLAS_CACHE
```

游戏目录需含归档和 Oodle。另可用 `--base` 传入补充目录。缓存需独立于输入。角色用 `chr c7500`，动作另指定片段，如 `anim c7500 a000_000000`。源码采用 MIT，BCnEncoder.Net 2.3.0 采用 MIT 或 Unlicense，其余依赖和导出数据各依原许可。
