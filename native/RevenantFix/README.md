# RevenantFix

在扩展联机队伍中处理复仇者召唤物、房间加入、断线重连和状态恢复。

Windows x64、VS 2022 C++ 桌面工具、Windows 10/11 SDK 和 CMake 3.21+。保留同级的 [common](../common/README.md)。在本目录执行。

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release -j 3
ctest --test-dir build -C Release --output-on-failure
```

`ELDENNR_COOP_GUARD` 的启动值由开关接口返回。状态接口始终空闲，投票接口返回 0。

使用 `build/Release/RevenantFix.dll`。游戏内的无缝联机环境需另行准备。构建和离线测试无需游戏、联机模块或其他源码树。`include/EffectApplyInterop.h` 提供效果互操作接口。测试用 Core 模拟库只在构建目录内生成。

基于 RogoShum 的 RevenantFix 1.0.1，提交 `d2ee3e767ffcd798d13ce2a0009e53ce5842d472`。保留上游召唤、权限和主机迁移实现。本项目增加局域网房间协议与加入检查、队友会话恢复、状态增量同步、奖励互操作、单人远征和菜单保护。旧的物品掉落修复只用于独立回归测试。

上游版权归 RogoShum，保留 [MIT 原许可](LICENSE.txt)。本项目改动为 MIT。[MinHook 和 HDE 许可](../common/minhook/LICENSE.txt)。

可在 CMake 配置时传入 `-DELDENNR_GAME_EXE="$env:NR_EXE"`，启用读取本地游戏映像的重连测试。联机检查的 TreeV1 和 SilentV1 接口同样返回 0。
