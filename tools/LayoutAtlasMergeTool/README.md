# LayoutAtlasMergeTool

合并图集布局并报告冲突。

## 准备

需要 .NET 8 SDK。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

基准、修改版和当前版 layout 文件，贴图另备。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./LayoutAtlasMergeTool.csproj -c Release
dotnet run -c Release --no-build -- merge base.layout mod.layout current.layout output.layout report.json
```
