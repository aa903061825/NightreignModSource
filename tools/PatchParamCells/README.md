# PatchParamCells

按计划修改参数单元格并生成核对报告。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

输入参数文件、定义目录、含旧值与目标值的 JSON 计划，输出文件选新路径。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./PatchParamCells.csproj -c Release
dotnet run -c Release --no-build -- config.json report.json
```
