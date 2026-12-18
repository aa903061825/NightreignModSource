# TaeEventPatch

按计划删除、复制或修订 TAE 事件。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

目标与来源 TAE、事件计划和新文件路径。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./TaeEventPatch.csproj -c Release
dotnet run -c Release --no-build -- target.tae source.tae plan.json output.tae
```
