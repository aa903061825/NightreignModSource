# 共享依赖

各模块从相邻的 `common` 目录读取源码。单独拷出模块时请保留这一层目录结构。使用 Windows x64、VS 2022 C++ 桌面工具和 Windows 10/11 SDK。PowerShell 脚本通过 vswhere 寻找 MSVC。可选 Python 步骤使用 Windows 的 `py -3` 启动器。

- [Dear ImGui](imgui/LICENSE.txt) 包括 Win32 和 DX12 后端，采用 MIT 许可。DamageMeter 的后端补丁单独保留在该模块内。
- [MinHook](minhook/LICENSE.txt) 采用 BSD 两条款许可，文件中同时保留 HDE 32/64 位版本的声明。
- `CombatTelemetry` 包含队友身份与快照接口，`NativeI18n` 包含翻译表工具与运行时头。`key_capture.h` 协调快捷键，`havok-capacity` 提供共享的容量和映像检查。以上项目代码采用 MIT 许可。

离线回放对应的游戏文件 SHA-256 为 `9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a`。涉及映像的测试只读自备文件。测试目录中名为 `nightreign.exe` 的拒绝测试宿主由测试程序复制而来。只有通过检查的目标版本才适合相应的运行时功能。
