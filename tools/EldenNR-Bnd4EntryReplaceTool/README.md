# EldenNR-Bnd4EntryReplaceTool

精确替换指定名称后缀的 BND4 成员。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

源 Binder、唯一成员后缀、替换文件及新输出路径。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./EldenNR-Bnd4EntryReplaceTool.csproj -c Release
dotnet run -c Release --no-build -- input.bnd.dcx member.bin replacement.bin output.bnd.dcx report.json
```
