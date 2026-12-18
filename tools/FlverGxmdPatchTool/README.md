# FlverGxmdPatchTool

核对并修订 FLVER 材质的 GXMD 数据。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

目标 FLVER、材质与参数定位、预期哈希和补丁值。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./src/FlverGxmdPatchTool.csproj -c Release
dotnet run --project src -c Release --no-build --
```

无参数调用用于查看入口提示。实际处理前请准备上述输入。
