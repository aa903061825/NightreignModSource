# WylderGrapple

追踪者钩索的墙面移动、松钩惯性、友方瞄准和倒地救援。使用随附的 ABI 头生成 `NightreignWylderGrapple.dll`。

Windows x64、PowerShell 7、VS 2022 的 C++ 桌面工具和 Windows 10/11 SDK。保留同级的 [common](../common/README.md)，在本目录执行，输出目录需为新目录。

```powershell
pwsh -NoProfile -File .\Build.ps1 -OutputDirectory .\build
```

离线回放使用自备的《黑夜君临》1.3.3.0 x64 文件。将其完整路径设为 `$env:NR_EXE`。安装 Python 3 和 pefile 后，配合 [GameplayFixes](../GameplayFixes/README.md) 的 DLL 核验 ABI 并回放。

```powershell
pwsh -NoProfile -File .\Build.ps1 -OutputDirectory .\replay -GameExecutable $env:NR_EXE -MindBridgeLibrary ..\GameplayFixes\build\NightreignGameplayFixes.dll
```

只有同时提供 `-ObserverCore` 和 `-ObserverPanel` 才回放可选救援观察器的跨模块调用。要求的两个 SHA-256 见 `contracts/DebugContract.generated.h`，缺失时单独报告跳过。

钩索动作还依赖配套 HKS。使用已有兼容脚本时无需生成。要从匹配版本生成，另装支持 Lua 5.1 的 lupa，指定 HksSemanticAdapter.py 和自备脚本。首步检查 `SOURCE_SHA`，两步都只替换指定函数并检查其余字节。

```powershell
py -3 .\Build-Hks.py --source $env:NR_HKS --parser $env:HKS_PARSER --output-directory .\wall
py -3 .\Build-ReleaseHks.py --source .\wall\c0000.hks --parser $env:HKS_PARSER --output-directory .\detach
```

本模块代码采用 MIT 许可。MinHook 及 HDE 见 [原许可](../common/minhook/LICENSE.txt)。
