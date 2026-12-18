# ERRWeaponPort

审计武器清单、参数闭包和变体权重。

## 准备

需要 Python 3.11+、PowerShell 7、PortKit 和 ERR-Port-Catalog。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

源目录、目标目录、导出的 CSV 或 TSV、独立输出目录。清单审计还需本地目录索引和带 package.json 的 --current。

## 使用

在本目录运行下列命令。

```powershell
python Audit-WeaponInventory.py --help
pwsh ./Invoke-ERRWeaponAssessment.ps1 -SourceRoot ./source -TargetRoot ./target -OutputRoot ./assessment
```
