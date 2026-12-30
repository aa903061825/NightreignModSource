# 塔之镇近景加载

控制塔之镇近景区块的加载和释放。默认进入距离 160 米，退出距离 180 米，按 End 切换原版。配置在 `farload.cfg`。

需要 Windows x64、Visual Studio 2022 C++ Build Tools 和 Windows SDK。在本目录运行以下命令。

```powershell
.\build.cmd
.\build.cmd check $env:NR_EXE
```

第二条命令运行离线测试。NR_EXE 指向本机对应版本的游戏程序，仅映射文件。构建输出 BeluratFarLoad.dll，与 farload.cfg 放在同一目录。

地图来源为 Belurat Tower Settlement（Nexus Mods 979），经原作者许可。近景加载代码采用 [MIT](../../LICENSE)。
