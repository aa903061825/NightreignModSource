# Nightreign-Regulation-CLI

检查、导出和写入 NR 参数。

## 准备

需要 .NET 10 SDK、Smithbox 2.2.4（MIT）、PowerShell 7、Git、[第三方声明](THIRD-PARTY-NOTICES.md)。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

NR regulation.bin、Smithbox 2.2.4 的 NR 定义与修改计划。发布到本地 dist/win-x64 还需要完整的干净 Smithbox Git 检出、Windows x64 运行时包和 Git。保留 ZstdNet 1.4.5 固定版本。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./src/Nightreign.Regulation.Cli/Nightreign.Regulation.Cli.csproj -c Release
pwsh ./Build.ps1 -Publish
./nr-regulation.cmd --help
```
