# FmgRowInventory

列出消息容器中的 FMG 文本行。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

自备 msgbnd.dcx，报告写入单独 JSON。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./FmgRowInventory.csproj -c Release
dotnet run -c Release --no-build -- item.msgbnd.dcx report.json
```
