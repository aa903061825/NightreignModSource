# TaeEventDump

按动作导出 TAE 事件 JSON。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

TAE 或动作包及对应版本的 TAE XML 模板，模板须由使用者提供。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./TaeEventDump.csproj -c Release
dotnet run --project . -c Release --no-build --
```

无参数调用用于查看入口提示。实际处理前请准备上述输入。
