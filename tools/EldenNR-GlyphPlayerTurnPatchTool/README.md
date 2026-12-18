# EldenNR-GlyphPlayerTurnPatchTool

用参考动作修订字形施法转向。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

a453、a451 参考 TAE 和 NR 事件模板。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./EldenNR-GlyphPlayerTurnPatchTool.csproj -c Release
dotnet run --project . -c Release --no-build --
```

无参数调用用于查看入口提示。实际处理前请准备上述输入。
