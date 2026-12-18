# EldenNR-RevenantRecall

根据目标版本生成召回逻辑的 ABI 并构建独立模块。

## 准备

需要 Python 3.11+、pefile、PowerShell 7、MSVC、MinHook（BSD 类）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

指定版本的游戏可执行文件和新输出目录。

## 使用

在本目录运行下列命令。

```powershell
python GenerateAbi.py --help
pwsh ./Build.ps1 -GamePath game.exe -OutputDirectory build
```
