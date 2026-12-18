# EldenNR-ShaderAdapter

为 Unity 特效处理 DXBC、DXIL、纹理和材质接口。

## 准备

需要 Python 3.11+、PowerShell 7、DXC（按上游许可）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

自备着色器输入、绑定说明与 Windows SDK 的 DXC。DxcBridge.cs 由 PowerShell 加载。

## 使用

在本目录运行下列命令。

```powershell
python combined_pass.py --help
pwsh -NoProfile -Command "Add-Type -Path ./DxcBridge.cs"
```
