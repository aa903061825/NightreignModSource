# EldenNR-LuaAI

编译 Lua 5.0 AI 脚本并注册到容器。

## 准备

需要 Python 3.11+、PowerShell 7、MSVC、Lua 5.0.3（MIT）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

把 Lua 5.0.3 源码放在 vendor/lua-5.0.3，编译后自备脚本源码、参考字节码和目标 Binder。

## 使用

在本目录运行下列命令。

```powershell
pwsh ./Build-Lua50.ps1
python compile_lua.py --help
```
