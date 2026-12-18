# EldenNR-TaeSoundIndexTool

按动作建立声音事件索引。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

动作容器和 TAE.Template.NR.xml。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./EldenNR-TaeSoundIndexTool.csproj -c Release
dotnet run -c Release --no-build -- binder input.anibnd.dcx TAE.Template.NR.xml report.json
```
