# EldenNR-TaeSourceAdapter

按计划追加动作并修订 TAE 引用。

## 准备

需要 PowerShell 7、TaeMergeTool、SoulsFormats（GPL-3.0）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

声明输入、输出、动作和引用规则的请求 JSON，输入 TAE、事件模板和引用映射。

## 使用

在本目录运行下列命令。

```powershell
pwsh ./Invoke-TaePlannedBuild.ps1 -RequestPath ./request.json
```

另有 Invoke-TaeAnimationAppend.ps1 和 Invoke-TaeReferencePatch.ps1。可用 Get-Help 查看各自必需参数。
