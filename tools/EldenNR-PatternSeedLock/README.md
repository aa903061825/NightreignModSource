# EldenNR-PatternSeedLock

测试特定游戏版本的选种逻辑。

## 准备

需要 Python 3.11+、pefile、PowerShell 7、MSVC、MinHook（BSD 类）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

游戏可执行文件、带 package.json 的输入目录和选择报告。构建会执行离线保护条件测试。

## 使用

在本目录运行下列命令。

```powershell
python GenerateSpec.py --help
pwsh ./Build.ps1 -OutputDirectory build -SourcePackageRoot package -SelectionReport selection.json -GameExe game.exe
```
