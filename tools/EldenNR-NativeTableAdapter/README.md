# EldenNR-NativeTableAdapter

校验与扩充原生质变表。

## 准备

需要 Python 3.11+、pefile、capstone。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

自备兼容 DLL、来源哈希、前次报告及增量方案。affinity-source.json 列出参考文件的相对位置与哈希，未附 authority 内容。

## 使用

在本目录运行下列命令。

```powershell
python extend_affinity.py --help
python rebase_affinity.py --help
```
