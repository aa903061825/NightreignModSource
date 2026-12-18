# EldenNR-Bnd4ExactMemberSyncTool

按策略同步两个 BND4 的选定成员。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

源、目标 Binder 与成员同步策略。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./EldenNR-Bnd4ExactMemberSyncTool.csproj -c Release
dotnet run -c Release --no-build -- source.bnd.dcx target.bnd.dcx policy.json output.bnd.dcx report.json
```
