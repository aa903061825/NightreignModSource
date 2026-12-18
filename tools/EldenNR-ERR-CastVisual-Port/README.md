# EldenNR-ERR-CastVisual-Port

转换施法动画片段与 FXR 资源引用。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）、HKLib（MIT）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

自备源与目标的 HKX、FXR、注册表和编号映射。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./EldenNR-ERR-CastVisual-Port.csproj -c Release
dotnet run --project . -c Release --no-build --
```

无参数调用用于查看入口提示。实际处理前请准备上述输入。
