# TpfMergeTool

合并 TPF、调整分辨率和纹理编码。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）、BCnEncoder.Net 2.3.0（MIT 或 Unlicense）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

输入 TPF、目标纹理、格式和尺寸策略，转换时自备 DDS。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./TpfMergeTool.csproj -c Release
dotnet run --project . -c Release --no-build --
```

无参数调用用于查看入口提示。实际处理前请准备上述输入。
