# RelicWeaponTypeFilter

让原生遗物效果条件识别武器类型 88、89、90、92、93、94、95。默认使用 `contracts` 的 ABI 头，生成 `NightreignRelicWeaponTypeFilter.dll`。

Windows x64、PowerShell 7、VS 2022 的 C++ 桌面工具和 Windows 10/11 SDK。在本目录执行，使用新的输出目录。

```powershell
pwsh -NoProfile -File .\Build.ps1 -OutputDirectory .\build
```

离线回放使用自备的《黑夜君临》1.3.3.0 x64 文件。将其完整路径设为 `$env:NR_EXE`。安装 Python 3 和 pefile 后，指定游戏文件即可重新提取 ABI。完整回放另需同版本的 `SpEffectParam.xml` 和自备 JSON。

```powershell
pwsh -NoProfile -File .\Build.ps1 -OutputDirectory .\replay -GameExecutable $env:NR_EXE -ParamDefinition $env:NR_PARAMDEF -FixtureManifest $env:NR_FIXTURE
```

JSON 顶层包含 `regulationPath`（本机绝对路径）、`regulationSha256`、`regulationVersion`、`paramDefSha256` 和 `affixes`。每种类型恰好一条，需含 `effectId`、`rawWeaponType`、完整 `spEffectCells` 和原行 `rowDataSha256`。脚本会按字段定义重排并校验行哈希。只有另传 `-StarterStackLibrary` 时才测试与旧版 StarterRelicStack 的两种加载顺序。

本模块采用 MIT 许可。可选脚本使用 [pefile](https://github.com/erocarrera/pefile)（MIT）。
