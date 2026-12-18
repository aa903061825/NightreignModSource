# EmoteWheel

提供表情轮盘、动作、快捷语、队伍聊天、屏蔽和联机大厅入口。构建生成 `NightreignEmoteWheel.dll` 与独立预览。

Windows x64、PowerShell 7、VS 2022 的 C++ 桌面工具和 Windows 10/11 SDK。保留同级的 [common](../common/README.md)，在本目录执行，输出目录需为新目录。

```powershell
pwsh -NoProfile -File .\Build.ps1 -SkipTests
```

运行时把自己的 PNG、JPG 或 GIF 放进 DLL 旁的 `assets/stickers`，自定义内容放进 `自定义表情`。可用下列命令绘制四张测试图。

```powershell
pwsh -File .\assets\New-TestImages.ps1 -OutputDirectory .\build\assets\stickers
```

缺省词表为空。要启用过滤，在自备目录创建 UTF-8 的 `blocked-words.json` 和 `blocked-words-lib.json`，每份可用 `{"words":["示例词"],"allow":["例外短语"],"t2s":"雲云"}`，空表用 `{}`。`t2s` 按繁、简成对排列。生成本地头文件后重建。

```powershell
py -3 .\Generate-Words.py $env:WORDS_DIR
pwsh -File .\Build.ps1 -OutputDirectory .\custom -SkipTests
```

完整离线测试需要 DX12、Windows 中文字体、WebP 解码支持和 Python 3.10+。脚本在输出目录生成测试表情和词表，执行四语预览与覆盖层测试。

```powershell
py -3 -m pip install Pillow
pwsh -File .\Build.ps1 -OutputDirectory .\checks
pwsh -File .\Verify-Overlay.ps1 -BuildDirectory .\checks -OutputDirectory .\overlay
```

`source/EmoteSerifFont.h` 内嵌用于大厅标签的 Noto Serif SC 子集，见 [OFL](third_party/NotoSerifSC-OFL.txt)。更新标签后可安装 fonttools，运行 `py -3 Generate-SerifFont.py <完整字体路径>`。

本模块代码采用 MIT 许可。第三方依赖包括 [Dear ImGui（MIT）](../common/imgui/LICENSE.txt) 和 [MinHook、HDE](../common/minhook/LICENSE.txt)。
