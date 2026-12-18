# SelectiveBhdExtract

按路径筛选并提取归档成员。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）、BouncyCastle.Cryptography 2.6.2（MIT 类）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

同组 BHD、BDT、外部 PEM 与游戏内部路径。可从 [UXM-Selective-Unpack](https://github.com/Nordgaren/UXM-Selective-Unpack) 或 [Nuxe](https://github.com/JKAnderson/Nuxe) 的 BinderKeys 自备匹配材料。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./SelectiveBhdExtract.csproj -c Release
dotnet run -c Release --no-build -- data.bhd data.bdt archive.pem output /path/to/member
```
