# EldenNR-HavokExactCmsgRouteTool

精确编辑动画消息路由、片段速度和选择器。

## 准备

需要 .NET 8 SDK、HKLib（MIT）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

注册表、HKX 行为图、选择器与事件路由配置。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./EldenNR-HavokExactCmsgRouteTool.csproj -c Release
dotnet run --project . -c Release --no-build --
```

无参数调用用于查看入口提示。实际处理前请准备上述输入。
