# EldenNR-HavokCmsgInspector

查询行为图的事件、节点和变量。

## 准备

需要 .NET 8 SDK、HKLib（MIT）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

注册表、HKX 行为图、查询字符串和报告路径。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./EldenNR-HavokCmsgInspector.csproj -c Release
dotnet run -c Release --no-build -- registry.xml graph.hkx QUERY report.json
```
