# BinderMergeTool

按成员身份合并、提取和复查 Binder。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）、测试用 PowerShell 7。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

BND 或 BHD 与 BDT、成员清单和策略文件。tests/OrderFixture 是合成样例生成器。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./BinderMergeTool.csproj -c Release
dotnet build ./tests/OrderFixture.csproj -c Release
$dotnet = (Get-Command dotnet).Source
pwsh ./tests/Test-AliasedStorage.ps1 -Dotnet $dotnet -ToolDll ./bin/Release/net8.0/BinderMergeTool.dll -FixtureDll ./tests/bin/Release/net8.0/OrderFixture.dll -EvidenceRoot ./evidence
```
