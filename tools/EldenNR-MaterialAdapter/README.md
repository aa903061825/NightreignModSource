# EldenNR-MaterialAdapter

重绑定 MATBIN 参数、采样器和材质风格。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）、PowerShell 7、FlverMergeTool、DXC。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

FLVER、MATBIN、纹理路径、目标材质与配置 JSON。部分命令需 DXC。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./StyleTransplant/StyleTransplant.csproj -c Release
pwsh ./Invoke-NativeMaterialAdapter.ps1 -Config config.json
```
