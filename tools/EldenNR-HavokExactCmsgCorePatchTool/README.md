# EldenNR-HavokExactCmsgCorePatchTool

按精确定位规则修订动作消息核心节点。

## 准备

需要 .NET 8 SDK、HKLib（MIT）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

注册表、HKX 行为图、节点身份和修订策略。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./EldenNR-HavokExactCmsgCorePatchTool.csproj -c Release
dotnet run --project . -c Release --no-build --
```

无参数调用用于查看入口提示。实际处理前请准备上述输入。
