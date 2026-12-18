# EldenNR-OfflineRenderer

从模型和材质约定准备离线 D3D12 场景。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）、Python 3.11+、PowerShell 7、Windows SDK、DXC。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

资产导出 JSON、材质合同、纹理和本地 dxc.exe。另需提供 helper 源文件和校准数据。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./AssetExport/AssetExport.csproj -c Release
python prepare_scene.py --help
```
