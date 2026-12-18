# HavokGraphMergeTool

检查和合并 Havok 节点、状态和转换。

## 准备

需要 .NET 8 SDK、HKLib（MIT）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

HKX 图、版本匹配的类型注册表和变更策略。创建冲突样例只需要注册表和全新输出目录。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./HavokGraphMergeTool.csproj -c Release
dotnet run -c Release --no-build -- create-transition-conflict-fixture registry.xml fixture report.json
```
