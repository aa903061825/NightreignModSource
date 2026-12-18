# EldenNR-FiveHero-ComponentKit

三方合并 EMEVD、FMG 与 Havok 行为图。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）、HKLib（MIT）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

基准、修改版和当前版文件。行为图另需版本匹配的 registry XML。先 audit，输出报告后再按报告处理冲突。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./BehaviorGraphMerge/BehaviorGraphMerge.csproj -c Release
dotnet build ./EmevdThreeWay/EmevdThreeWay.csproj -c Release
dotnet build ./FmgThreeWay/FmgThreeWay.csproj -c Release
dotnet run --project EmevdThreeWay -c Release --no-build -- audit base.emevd mod.emevd current.emevd report.json
```

EmevdThreeWay 处理地图事件，FmgThreeWay 处理文本行，BehaviorGraphMerge 处理图节点与绑定。各工程单独输出，不需要额外合并脚本。
