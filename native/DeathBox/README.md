# DeathBox

记录死亡掉落，处理联机队伍中的箱子选择和同步。默认构建生成 `NightreignDeathBox.dll` 并运行离线自检。

Windows x64、PowerShell 7、VS 2022 的 C++ 桌面工具和 Windows 10/11 SDK。保留同级的 [common](../common/README.md)，在本目录执行，输出目录需为新目录。

```powershell
pwsh -NoProfile -File .\Build.ps1
```

默认关闭服务器功能。要连接自备的兼容服务，把 [示例](deathbox-server.txt.example) 复制为 DLL 旁的 `deathbox-server.txt`，首行填服务基址，例如 `https://example.invalid/lobby/v1/`。环境变量 `ELDENNR_LOBBY_URL` 优先。无地址或填 `off` 时不创建身份文件、不发请求。启用后首次运行会生成 `deathbox-identity.txt`，仅供本机使用。

离线回放使用自备的《黑夜君临》1.3.3.0 x64 文件。将其完整路径设为 `$env:NR_EXE`。安装 Python 3 和 pefile 后可重建并对照 ABI 头。

```powershell
pwsh -NoProfile -File .\Build.ps1 -OutputDirectory .\replay -GameExecutable $env:NR_EXE
```

本模块代码采用 MIT 许可。MinHook 及 HDE 见 [原许可](../common/minhook/LICENSE.txt)。
