# HksSemanticAdapter

解析 HKS 函数、编号和调用关系，校验调度逻辑。

## 准备

需要 Python 3.11+、lupa.lua51、pytest，按需使用 DSLuaDecompiler（MIT）和 Lua（MIT）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

自备源与目标 HKS、函数修改策略、合同测试用的 Lua 和 profile JSON。Lua 5.0 回调测试需要 DSLuaDecompiler 的 lua502.dll。

## 使用

在本目录运行下列命令。

```powershell
python HksSemanticAdapter.py --help
python -m pytest -q
```
