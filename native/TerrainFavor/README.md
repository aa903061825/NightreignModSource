# TerrainFavor

实现地形赐福、火山锻造和词条升阶。默认使用随附的编号和字段表，生成 `NightreignTerrainFavor.dll` 并运行自检、克隆和重铸回归。

Windows x64、PowerShell 7、VS 2022 的 C++ 桌面工具和 Windows 10/11 SDK。在本目录执行，使用新的输出目录。

```powershell
pwsh -NoProfile -File .\Build-TerrainFavor.ps1 -OutputDirectory .\build
```

仅更新目录表时需要 Python 3.10+、自备的 MOD 参数文件、InspectParamRows.exe 和 NR 的 PARAMDEF 目录。命令会更新本目录内的生成头，先保留原文件再执行。武器表生成器沿用现有金色词条池，诅咒表依赖当前阶梯表。

```powershell
py -3 .\gen_catalog.py $env:REGULATION --inspect $env:INSPECT --defs $env:NR_DEFS
py -3 .\gen_curses.py $env:REGULATION --inspect $env:INSPECT --defs $env:NR_DEFS
```

本模块采用 MIT 许可。Windows BCrypt 随系统提供，外部参数工具和依赖按各自许可使用。
