# InspectParamRows

按表名、行号和字段导出参数。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

ER 或 NR 的 regulation.bin、匹配版本的 Paramdef XML、行号和输出路径。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./InspectParamRows.csproj -c Release
dotnet run -c Release --no-build -- nr regulation.bin Defs SpEffectParam 12003018 row.json
```
