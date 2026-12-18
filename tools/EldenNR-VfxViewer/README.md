# EldenNR-VfxViewer

用 AssetReader 读取模型、顶点和动画。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）、HKLib（MIT）、FbxImporter db2f36b，许可未核实。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

自备 FLVER、HKX、骨架与请求参数。只提供读取器。SplineCompressedAnimation.cs 从外部 FbxImporter 工程链接。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./AssetReader/AssetReader.csproj -c Release
dotnet run --project AssetReader -c Release --no-build --
```

无参数调用用于查看入口提示。实际处理前请准备上述输入。
