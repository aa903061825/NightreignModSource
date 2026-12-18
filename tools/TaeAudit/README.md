# TaeAudit

检查动作引用和 HKX 依赖是否闭合。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

动作 Binder、TAE 模板、动作编号和可用 HKX 清单。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./TaeAudit.csproj -c Release
dotnet run --project . -c Release --no-build --
```

无参数调用用于查看入口提示。实际处理前请准备上述输入。
