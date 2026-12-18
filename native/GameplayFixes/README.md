# GameplayFixes

把异常状态、联机物品、投射物、特效过滤、角色行为及输入修复编入 `NightreignGameplayFixes.dll`。

Windows x64、PowerShell 7、VS 2022 的 C++ 桌面工具和 Windows 10/11 SDK。保留同级的 [common](../common/README.md)，在本目录执行，输出目录需为新目录。

```powershell
pwsh -NoProfile -File .\Build.ps1 -OutputDirectory .\build
```

离线回放使用自备的《黑夜君临》1.3.3.0 x64 文件。将其完整路径设为 `$env:NR_EXE`。完整测试还需 VS 自带的 ml64。测试会把游戏文件映射到测试进程，游戏不会启动。

```powershell
pwsh -NoProfile -File .\Build.ps1 -OutputDirectory .\replay -GameExecutable $env:NR_EXE
```

可选的联机兼容测试需要 Python 3 和 pefile。将四份自备的 `RevenantFix.dll` 分别放到 `$env:RF_FIXTURES` 下的 `public`、`source`、`new-reconnect`、`current-new-reconnect`。对应 SHA-256 前缀为 `c9906d76`、`9e268ae9`、`3d1e3219`、`4835f058`。验证脚本在输出目录内生成反例。

```powershell
pwsh -NoProfile -File .\tests\Test-Revenant.ps1 -BuildDirectory .\build -Fixtures $env:RF_FIXTURES
```

检查特效来源表时，将 `$env:REGULATION` 和 `$env:SOULS_FORMATS` 指向适配的参数文件及自备的 SoulsFormats.dll。后者遵循其上游许可。

```powershell
py -3 -I .\modules\effects\sim_sources.py $env:REGULATION $env:SOULS_FORMATS
```

本模块代码采用 MIT 许可。MinHook 及 HDE 见 [原许可](../common/minhook/LICENSE.txt)。
