# EldenNR-SpellTrace

按效果 ID 生成法术追踪模块。

## 准备

需要 PowerShell 7、MSVC、Windows SDK、MinHook（BSD 类）。版本、获取位置和第三方条款见[工具依赖表](../README.md)。

含 effectIds 和目标镜像身份的请求 JSON、匹配的游戏文件及 ../deps/native-headers/EffectApplyInterop.h。

## 使用

在本目录运行下列命令。

```powershell
pwsh ./Build-SpellTrace.ps1 -RequestPath request.json -OutputDirectory build
```

EffectApplyInterop.h 须由兼容的原生核心提供。默认镜像位于 tools 父目录下的 inputs/nr/nightreign.exe。构建脚本会核对所选观察点所需的镜像版本。
