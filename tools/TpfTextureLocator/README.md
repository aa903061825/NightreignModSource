# TpfTextureLocator

在资源包中按贴图名定位 TPF 成员。

## 准备

需要 PowerShell 7、BinderMergeTool 及自备 Oodle。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

资源根目录、纹理名称列表和报告文件路径。

## 使用

在本目录运行下列命令。

```powershell
pwsh ./Find-TpfTexture.ps1 -Root ./assets -TextureName example -Report ./report.json -Recurse
```
