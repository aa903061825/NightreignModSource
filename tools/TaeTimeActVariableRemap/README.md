# TaeTimeActVariableRemap

重映射 TimeAct 事件变量。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

原始 TAE 和变量映射 JSON。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./TaeTimeActVariableRemap.csproj -c Release
dotnet run -c Release --no-build -- input.tae config.json output.tae report.json
```
