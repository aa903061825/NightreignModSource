# BnkMergeTool

三方合并 Wwise 音频库。

## 准备

需要 .NET 8 SDK。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

三个版本的 BNK，选择冲突保留 Current 或 Mod。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./BnkMergeTool.csproj -c Release
dotnet run -c Release --no-build -- threewaymerge base.bnk mod.bnk current.bnk out.bnk report.json Current
```
