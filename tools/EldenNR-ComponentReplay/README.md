# EldenNR-ComponentReplay

提供参数、事件、HKS、TAE、容器和 Wwise 适配器。

## 准备

需要 .NET 8 SDK、HKLib（MIT）、Python 3.11+、lupa、PowerShell 7、Node 24 和 @cccode/fxr，按需构建 BinderMergeTool、TaeMergeTool、参数 CLI 与 FiveHero 子工具。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

选择 adapters 下的脚本并提供源、目标、计划、哈希与单独输出目录。projectRoot 指向 tools 的父目录，检查文件位于其 work 子目录。owner_*.ps1 为供调用方加载的函数库。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./adapters/HavokExactCmsgDeep/EldenNR-HavokExactCmsgRouteDeepTool.csproj -c Release
dotnet build ./adapters/SoteTargetBehavior/SoteTargetBehaviorPatch.csproj -c Release
python adapters/Invoke-HksThreeWayAdapter.py --help
node adapters/fxr_texture_resource_list.mjs --help
```

通过 `Get-Help ./adapters/Invoke-RegulationPlanAdapter.ps1 -Full` 检查脚本入参。事件语义核对需 DarkScript3 的 nr-common.emedf.json。HKS 用 HksSemanticAdapter，声音用 WwiseEventPort，行为图使用这里的两个 C# 子工程和 HavokGraphMergeTool。独立脚本可单用，owner 与 batch 文件提供底层函数，依赖调用方传入 request、输入目录及变更记录。

`text_audio_batch.py` 检查 Lua 5.1 寄存器上限。安装 lupa 后可运行 `py -3 -m unittest discover -s Tests`。
