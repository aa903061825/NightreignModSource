# EldenNR-HavokSelectorOptions

压缩行为图选择器并校验变量和请求路由。

## 准备

需要 Python 3.11+、lupa、PowerShell 7、HavokGraphMergeTool、HKLib（MIT）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

行为图、注册表、选项配置 JSON 与 HKS。脚本请求中的 projectRoot 取 tools 父目录。

## 使用

在本目录运行下列命令。

```powershell
python compact_selectors.py --help
pwsh ./Invoke-HavokSelectorOptions.ps1 -RequestPath request.json -ReportPath report.json
```
