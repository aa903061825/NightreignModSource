# ParamTypedRemapTool

依据字段类型修订参数引用。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

源参数、Paramdef、Meta XML 和声明映射的策略文件。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./ParamTypedRemapTool.csproj -c Release
dotnet run -c Release --no-build -- apply source.bin output.bin Defs Meta policy.json report.json
```
