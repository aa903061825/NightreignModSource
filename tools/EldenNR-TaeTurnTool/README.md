# EldenNR-TaeTurnTool

读取和编辑动作转向窗口。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

源 TAE、转向事件定义、选定动作和编辑策略。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./EldenNR-TaeTurnTool.csproj -c Release
dotnet run --project . -c Release --no-build --
```

无参数调用用于查看入口提示。实际处理前请准备上述输入。
