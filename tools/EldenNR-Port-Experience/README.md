# EldenNR-Port-Experience

按对象、症状或关键字查询本地移植案例。

## 准备

需要 Python 3.11+。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

每个 JSON 文件对应一个案例，提供 caseId、match、kind、confidence、decision、evidence 和 reusePolicy。decision 包含 summary、useWhen、avoid 和 boundaries。

## 使用

在本目录运行下列命令。

```powershell
python scripts/experience_cli.py --registry cases query --text TAE
```
