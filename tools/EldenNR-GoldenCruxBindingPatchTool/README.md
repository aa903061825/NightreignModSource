# EldenNR-GoldenCruxBindingPatchTool

修订技能片段的行为绑定。

## 准备

需要 .NET 8 SDK、HKLib（MIT）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

类型注册表、源 HKX 和目标 HKX。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./EldenNR-GoldenCruxBindingPatchTool.csproj -c Release
dotnet run -c Release --no-build -- registry.xml source.hkx target.hkx output.hkx report.json
```
