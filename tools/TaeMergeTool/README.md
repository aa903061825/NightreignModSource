# TaeMergeTool

合并动作、事件组和时间轴。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

基准、修改版、当前版 TAE 及合并策略。盘点可使用单个 TAE。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./TaeMergeTool.csproj -c Release
dotnet run -c Release --no-build -- inventory input.tae report.json
```
