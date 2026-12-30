# 黑夜君临 MOD 源码

《艾尔登法环 黑夜君临》MOD 的效果实现：原生 DLL、效果生成脚本、移植和编辑工具。

## 目录

| 目录 | 内容 |
| --- | --- |
| [native](native/) | 14 个原生 DLL、方案码和共享代码。深渊与永夜、玩法核心、结算与战绩、联机修复等见下表。 |
| [content](content/) | 把效果写进参数、事件、HKS、TAE、FXR、ESD 和文本的脚本与数据，按天赋树、遗物、永夜、任务、掉落池、地图、角色、法术、武器等分组。 |
| [tools](tools/) | 参数、事件、动作、行为图、容器、特效、声音的编辑工具，地图和角色导出器，以及法术、武器、外部动作和特效的移植工具。 |
| [packs](packs/) | 作者包：用自己的 DLL 和内容包添加潜在能力、任务和效果，整合包更新后不用重做。说明、格式和示例。 |
| [workshop](workshop/) | 皮肤制作说明：皮肤包、部件开关、发光材质、表情，附可直接导入的示例。 |

每个模块和工具有自己的 README，写明前置、构建命令和需要自备的输入。

## 原生模块

| 用途 | 模块 |
| --- | --- |
| 深渊、永夜、天赋树、结算与方案码 | [Abyss](native/Abyss/)、[RoguelikeCore](native/RoguelikeCore/)、[PlanData](native/PlanData/) |
| 伤害统计与赞赏、表情和聊天、死亡箱 | [DamageMeter](native/DamageMeter/)、[EmoteWheel](native/EmoteWheel/)、[DeathBox](native/DeathBox/) |
| 玩法与联机修复、钩索 | [GameplayFixes](native/GameplayFixes/)、[RevenantFix](native/RevenantFix/)、[WylderGrapple](native/WylderGrapple/) |
| HKS 内存与稳定性 | [HksGcBudget](native/HksGcBudget/)、[HksMethodEdgeFix](native/HksMethodEdgeFix/) |
| 遗物配置容量、武器筛选与地形赐福 | [RelicLoadoutCapacity](native/RelicLoadoutCapacity/)、[RelicWeaponTypeFilter](native/RelicWeaponTypeFilter/)、[TerrainFavor](native/TerrainFavor/) |
| 塔之镇近景加载 | [BeluratFarLoad](native/BeluratFarLoad/) |

共享依赖在 [common](native/common/)。联机修改器检测不随源码提供，保留接口和空实现。

## 前置

- Windows x64，PowerShell 7
- Visual Studio 2022 C++ Build Tools、Windows SDK、CMake
- .NET 8 SDK（个别工具要 .NET 10）
- Python 3.11 以上，Node.js 24，构建方案码另需 Zig

## 不包含

- 游戏文件和从游戏解出的资源。需要时从自己的正版游戏导出。
- 其他 MOD 的数据和素材（ERR、MMV 等），以及第三方 DLL（如无缝联机）。
- 第三方工具和库本身，[tools](tools/README.md) 里列了版本、许可和放置位置。
- 衣柜和姿态插件、启动器、构建产物。独立质变只提供改表工具和增量方案。

`content` 里的脚本是各效果实际使用的那一版，每一步都建立在前一步的结果上，不能从原版游戏一键重建整个 MOD。各系统的 README 写了输入和顺序。卡池、盟誓、技艺与战斗修复的增量见 [效果索引](content/order.json)。

## 许可

本项目代码采用 [MIT](LICENSE)，[tools/EldenNR.ContentMerge](tools/EldenNR.ContentMerge/) 除外，它使用 SoulsFormats，采用 [GPLv3](tools/EldenNR.ContentMerge/LICENSE)。第三方代码、字体和依赖按各自许可，见 [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)。

部分代码与图标改编自『漫步深渊』，经原作者授权。塔之镇的路线、地图切换与赐福重生逻辑重写自 Belurat Tower Settlement（Nexus Mods 979），经原作者许可。

游戏及其数据的版权归 FromSoftware / BANDAI NAMCO 所有。
