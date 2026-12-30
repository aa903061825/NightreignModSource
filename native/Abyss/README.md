# Abyss

实现深渊和永夜的出击界面、联机状态、局内参数与奖励、天赋、遗物及塔之镇逻辑。DLL 的入口在 `src/dll_main.cpp`，参数和事件生成器在 `tools/`。局内发奖需要配合 [RoguelikeCore](../RoguelikeCore/README.md) 及匹配的游戏数据。

## 构建

Windows x64，PowerShell 7.2+，VS 2022 的 C++ 桌面开发工具、Windows SDK、CMake 3.21+。CMake 可用 VS 自带版本。在本目录执行以下命令。

```powershell
pwsh -NoProfile -File .\Build-Abyss.ps1
```

输出为 `build/native-build/bin/EldenNR-Abyss.dll`。可用 `-WorkRoot` 指定新的构建目录。脚本核对源码和已有资源的指纹。仅编译 DLL 不需要游戏、字体、资源包或联网配置。

## 离线验证

另需 Python 3.10+ 和可创建设备的 D3D12 环境。以下命令会构建 DLL、预览程序和测试程序，运行 41 个场景，包括结算时读取潜在能力的测试。每个场景有独立日志，任一失败返回 1，仅缺输入返回 2。完整结果见构建目录下的 `offline-*/results.json`。可加 `--tests-only` 复用同一份测试构建。

```powershell
py -3 -B scripts/build_test_v2.py --reference .\inputs\previous --current .\inputs\current --curse .\inputs\curse --steam .\inputs\steam_api64.dll --game .\inputs\nightreign.exe
```

| 自备输入 | 用途 |
| --- | --- |
| `previous`、`current` | 从两版参数分别导出 SpEffectParam、ChaosMatchingCorrectParam、ChaosMatchingMutationCategoryParam、ItemLotParam_enemy、LotResultPlayAreaParam、SessionRewardByModeRankParam、GameSystemCommonParam、NpcThinkParam 和 ShopLineupParam。 |
| `curse` | 含诅咒行的 SpEffectParam，以及 ChaosMatchingCorrectParam、ShopLineupParam、GameSystemCommonParam，均为 `.param`。 |
| `nightreign.exe` | 单人匹配回归测试只读本地游戏映像。 |
| `steam_api64.dll` | 从自己的游戏目录取得。测试只映射文件以核对 Steam Input 接口。 |

未提供表时，只运行不依赖参数的场景。测试使用内存副本，要求相符的表布局和 MOD 行号，任意版本的原版表可能无法通过。

### 扩展接口测试

先构建上述离线测试，再用 Core 构建脚本的 `-PolicyProbeDll` 选项生成自测库。在空目录中把自测库 `RewardEligibility-PolicyProbe.dll` 复制为 `NightreignRoguelikeCore.dll`。在该目录的 `fonts/` 下准备 `NotoSerifSC-Regular.ttf`、`NotoSerifSC-Regular-relic.ttf` 和 `NotoSerifSC-SemiBold-i18n.ttf`，可用同款 OFL 字体的副本。在该目录运行 `AbyssPackTests.exe`，参数为自测库副本的完整路径。请勿传入运行版 DLL。

## 本地资源与服务

图形界面运行时从 DLL 同目录读取 `abyss_ui.pak` 和 `fonts/NotoSerifSC-{Regular,SemiBold}.ttf`。可先放到构建目录的 `runtime-assets/` 再构建。缺少 `belurat_cull.bin` 时会跳过塔之镇的额外遮挡剔除。结算图集 `abyss_settle.pak` 可用 `py -3 tools/make_settle_pak.py <图片目录>` 生成。安装 NumPy、Pillow，在该目录准备 `kudos-emblem.png`、`fx-flare.png`、`fx-ring.png`、`fx-trail.png`，生成后将图集放到 DLL 旁。未提供图集时使用程序绘制的图形。资源包、参数与事件的生成方法见 [工具说明](tools/README.md)。

致谢、百科和方案站默认关闭。要接入自有服务，将 `abyss-online.ini.example` 复制为 DLL 旁的 `abyss-online.ini`，逐节设置 `enabled=1`。Credits 和 Wiki 使用完整 HTTPS URL，Plans 使用 HTTPS 站点根地址、临时 pass 及 Unix 秒级到期时间，剩余有效期须超过 60 秒。请勿提交本地配置。联机房间使用游戏自身的接口。

## 来源与许可

本项目原创代码采用 MIT。部分代码与图标改编自『漫步深渊』，经原作者授权，涉及界面、渲染、参数、旗标和事件。塔之镇的路线和赐福重生逻辑经原作者许可，重写自 Belurat Tower Settlement（Nexus 979）的 FatePrelude 模块。Dear ImGui 为 MIT，MinHook 为 BSD-2-Clause，HDE 另有原许可。详见 [第三方声明](THIRD_PARTY_NOTICES.txt)。
