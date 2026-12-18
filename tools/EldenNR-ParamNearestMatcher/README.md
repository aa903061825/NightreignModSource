# EldenNR-ParamNearestMatcher

按字段差异查找最接近的目标行。

## 准备

需要 .NET 10 SDK、Smithbox 2.2.4（MIT）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

源、目标 regulation.bin，参数定义目录、表名和源行号。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./EldenNR-ParamNearestMatcher.csproj -c Release
dotnet run --project . -c Release --no-build --
```

无参数调用用于查看入口提示。实际处理前请准备上述输入。
