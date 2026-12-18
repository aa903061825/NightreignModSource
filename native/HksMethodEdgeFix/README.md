# HksMethodEdgeFix

修复 HKS 垃圾回收遍历闭包时遗漏的方法引用。生成 `NightreignHksMethodEdgeFix.dll`，只安装闭包访问修复。

Windows x64、PowerShell 7、VS 2022 的 C++ 桌面工具和 Windows 10/11 SDK。保留同级的 [common](../common/README.md)，在本目录执行，输出目录需为新目录。

```powershell
pwsh -NoProfile -File .\Build.ps1 -OutputDirectory .\build
```

离线回放使用自备的《黑夜君临》1.3.3.0 x64 文件。将其完整路径设为 `$env:NR_EXE`。基本测试只需增加 `-GameExecutable`。扩展测试需要 Python 3 和 pefile，在测试进程验证生命周期和历史记录逻辑。

```powershell
pwsh -NoProfile -File .\Build.ps1 -OutputDirectory .\replay -GameExecutable $env:NR_EXE -ExtendedTests
```

本模块代码采用 MIT 许可。MinHook 及 HDE 见 [原许可](../common/minhook/LICENSE.txt)。
