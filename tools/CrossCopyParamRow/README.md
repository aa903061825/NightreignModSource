# CrossCopyParamRow

跨参数文件复制选定行。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

源与目标 regulation.bin、两侧定义、表名和行号映射。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./CrossCopyParamRow.csproj -c Release
dotnet run --project . -c Release --no-build --
```

无参数调用用于查看入口提示。实际处理前请准备上述输入。
