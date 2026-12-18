# RelicLoadoutCapacity

修复重新加载遗物配装时的容量限制。运行模块是 `NightreignRelicLoadoutCapacity.dll`，`RelicCodecFixture.dll` 只用于测试。

Windows x64、PowerShell 7、VS 2022 的 C++ 桌面工具和 Windows 10/11 SDK。保留同级的 [common](../common/README.md)，在本目录执行，输出目录需为新目录。

```powershell
pwsh -NoProfile -File .\Build.ps1 -OutputDirectory .\build
```

离线回放使用自备的《黑夜君临》1.3.3.0 x64 文件。将其完整路径设为 `$env:NR_EXE`。下面的编解码测试只操作私有映像与合成数据，无需存档。

```powershell
pwsh -File .\tests\Run-Tests.ps1 -GameExecutable $env:NR_EXE -FixtureLibrary .\build\RelicCodecFixture.dll -OutputDirectory .\codec
```

本模块代码采用 MIT 许可。MinHook 及 HDE 见 [原许可](../common/minhook/LICENSE.txt)。
