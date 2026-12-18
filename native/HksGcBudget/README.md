# HksGcBudget

调整 HKS 垃圾回收步长、Lua、图形、音频和主堆预算，复用相同着色器数据。生成 `NightreignHksGcBudget.dll`。

Windows x64、PowerShell 7、VS 2022 的 C++ 桌面工具和 Windows 10/11 SDK。保留同级的 [common](../common/README.md)，在本目录执行，输出目录需为新目录。

```powershell
pwsh -NoProfile -File .\Build.ps1 -OutputDirectory .\build
```

离线回放使用自备的《黑夜君临》1.3.3.0 x64 文件。将其完整路径设为 `$env:NR_EXE`。可选测试检查内存预算、原程序映像、重复应用及不匹配时的拒绝路径。

```powershell
pwsh -NoProfile -File .\Build.ps1 -OutputDirectory .\replay -GameExecutable $env:NR_EXE
```

本模块及 [共享容量代码](../common/havok-capacity) 采用 MIT 许可。使用 Windows BCrypt。
