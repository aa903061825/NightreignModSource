# EldenNR-TaeEventDumpTool

从动作文件或容器提取事件和参数。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

TAE、动作容器、匹配版本的 TAE XML 模板和导出范围。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./EldenNR-TaeEventDumpTool.csproj -c Release
dotnet run --project . -c Release --no-build --
```

无参数调用用于查看入口提示。实际处理前请准备上述输入。
