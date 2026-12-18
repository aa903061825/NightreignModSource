# ESDLang

用本地 CLI 检查、编辑或新建 ESD 对话状态。

## 准备

需要 .NET 8 SDK、SoulsFormats（GPL-3.0）、ESDLang 9fa7fa9，EzSemble、Doc、DLSE 的许可未核实，仅外部引用。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

表达式检查无需游戏文件。编辑需对话 Binder、成员 ID、预期哈希和状态 JSON。按总说明单独获取 ESDLang 源码并调整导入。

## 构建与使用

在本目录运行下列命令。

```powershell
dotnet build ./LocalCli/EldenNR.EsdCli.csproj -c Release
dotnet run --project LocalCli -c Release --no-build -- expression "1 + 2"
```
