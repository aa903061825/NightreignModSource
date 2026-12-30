# DamageMeter

记录伤害、异常积累、结算评分、队伍站位和队友赞赏，绘制 DX12 实时面板。默认构建包含预览程序、单元测试和 DLL 自检。

Windows x64、PowerShell 7、VS 2022 的 C++ 桌面工具和 Windows 10/11 SDK。保留同级的 [common](../common/README.md)，在本目录执行，输出目录需为新目录。默认测试会从同级 [Abyss](../Abyss/) 的 `src/relic_settle.inc` 读取评分函数进行对照。只编译 DLL 可用 `-Target Dll`。另需带 py 启动器的 Python 3.10+。

```powershell
py -3 -m pip install "Pillow>=10.1"
pwsh -NoProfile -File .\Build.ps1
```

连同 `build/assets` 一起使用 `build/NightreignDamageMeter.dll`。默认用 `make_atlas.py` 生成简易图集，职业头像用数字表示。可按 `source/DmUiAtlas.inc` 的坐标自制 2048×1024 的 `assets/ui/dm_ui.png`，构建时优先使用它。

在支持 DX12 的桌面会话里可运行额外的 GPU 回读测试。它会新建隔离桌面，检查真实 DLL 的绘制和 8 次截图。

```powershell
py -3 -m pip install pywin32
pwsh -NoProfile -File .\tests\Test-Overlay.ps1
```

`source/imgui_patched/imgui_impl_dx12.cpp` 基于共享后端修改。已存在的字形纹理通过每帧上传缓冲和当前命令列表更新，避免在 Present 线程同步等待 GPU。另保留常规纹理更新的次数和等待时间统计。

覆盖层必需的 Noto Serif SC Regular、Semibold 和 Cinzel Bold 随附于 `assets/fonts`，见 [Noto OFL](assets/fonts/OFL.txt) 和 [Cinzel OFL](assets/fonts/OFL-Cinzel.txt)。需要更多繁中、日文字形时，可从 [Noto CJK](https://github.com/notofonts/noto-cjk) 的相应字重制作补充字库，命名为 `NotoSerifSC-Regular-i18n.ttf`、`NotoSerifSC-Semibold-i18n.ttf`，单文件不超过 8 MiB，放入同目录后重建。

本模块代码采用 MIT 许可。第三方依赖包括 [Dear ImGui（MIT）](../common/imgui/LICENSE.txt) 和 [MinHook、HDE](../common/minhook/LICENSE.txt)。

设置 `NR_EXE` 为本地游戏程序的完整路径，暂停与缩圈速度测试会额外核对文件字节。
