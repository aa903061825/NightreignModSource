# TaeExactEventEditTool

按精确位置和参数布局编辑动作事件。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

目标、参考 TAE 和带定位信息的计划。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./src/TaeExactEventEditTool.csproj -c Release
dotnet run --project src -c Release --no-build -- target.tae source.tae plan.json output.tae
```
