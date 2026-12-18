# EldenNR-AilmentLifecycle

生成异常状态生命周期合同并构建原生逻辑。

## 准备

需要 Python 3.11+、pefile、PowerShell 7、MSVC、MinHook（BSD 类）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

前后两版 SpEffect 导出、目标可执行文件、起始编号。将 prepare.py 的输出交给 Build.ps1。

## 使用

在本目录运行下列命令。

```powershell
python prepare.py --help
pwsh ./Build.ps1 -ContractDirectory ./contract -OutputDirectory ./build
```
