# FlverMergeTool

写入特效几何、武器模型、材质和挂点。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）、BCnEncoder.Net 2.3.0（MIT 或 Unlicense）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

源和目标 FLVER、绑定策略、必要时提供 DDS 或 RGBA。单模型或目录可直接生成材质清单。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./FlverMergeTool.csproj -c Release
dotnet run -c Release --no-build -- material-inventory input.flver report.json
```
