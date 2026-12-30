# 第三方声明

本仓库自写代码采用 [MIT](LICENSE)。下列来源保留各自的许可，MIT 不替代它们。

## 改编与重写

| 来源 | 涉及部分 | 说明 |
| --- | --- | --- |
| 『漫步深渊』 | `native/Abyss` 的界面、等级展示、D3D12 渲染、HDR 合成、游戏状态读取、参数更新，`tools` 下的资源生成、迁移、旗标、事件与验证代码；`assets/src` 的三份图标原画 | 经原作者授权。详见 [native/Abyss/THIRD_PARTY_NOTICES.txt](native/Abyss/THIRD_PARTY_NOTICES.txt) |
| Belurat Tower Settlement（Nexus Mods 979） | `native/Abyss` 的塔之镇路线、地图切换与赐福重生逻辑及 `content/maps/belurat` 的地图处理 | 重写自其 FatePrelude 模块，经原作者许可 |
| RevenantFix（RogoShum） | `native/RevenantFix` | MIT，见 [native/RevenantFix/LICENSE.txt](native/RevenantFix/LICENSE.txt) |

[塔之镇近景加载](native/BeluratFarLoad/) 和 [地图编辑脚本](content/maps/authoring/) 是本项目对塔之镇的扩展，原作署名及许可见上表。

## 随附的代码和字体

| 组件 | 许可 | 位置 |
| --- | --- | --- |
| Dear ImGui | MIT | `native/common/imgui/LICENSE.txt`、`native/Abyss/third_party/imgui/LICENSE.txt` |
| MinHook（含 HDE 32/64） | BSD-2-Clause | `native/common/minhook/LICENSE.txt`、`native/Abyss/third_party/minhook/LICENSE.txt` |
| Noto Serif SC | SIL Open Font License 1.1 | `native/DamageMeter/assets/fonts/OFL.txt`、`native/EmoteWheel/third_party/NotoSerifSC-OFL.txt`、`native/Abyss/assets/fonts/OFL.txt` |
| Cinzel | SIL Open Font License 1.1 | `native/DamageMeter/assets/fonts/OFL-Cinzel.txt` |

以下文件列出了各模块的来源与授权。[Abyss](native/Abyss/THIRD_PARTY_NOTICES.txt)、[RoguelikeCore](native/RoguelikeCore/THIRD_PARTY_NOTICES.txt)、[PlanData](native/PlanData/THIRD_PARTY_NOTICES.txt)。

## 自备的依赖

不随仓库分发，由使用者按各自许可取得。版本和放置位置见 [tools/README.md](tools/README.md)。

- WitchyBND、SoulsFormatsNEXT、yonder、Nuxe：GPL-3.0。`tools/patches` 里对 SoulsFormats 的补丁随附其 GPL-3.0 许可。`tools/EldenNR.ContentMerge` 使用 SoulsFormats，整个程序采用 GPL-3.0；另用 ZstdNet（BSD-3-Clause）。
- HKLib、Smithbox、DSLuaDecompiler、Lua：MIT。`tools/patches` 里对 HKLib 的补丁随附其许可。
- Atlas 导出器使用 Smithbox、HKLib、SoulsFormatsNEXT 和 [BCnEncoder.Net 2.3.0](https://github.com/Nominom/BCnEncoder.NET)（MIT 或 Unlicense）。地图连接检查工具使用 Smithbox 的 Andre.SoulsFormats。
- CCCode FXR：Unlicense。SoulsIds、ESDLang 的 Script 部分：Apache-2.0。
- DarkScript3、FbxImporter、rewwise 等：以上游仓库的条款为准。
- Oodle、Havok SDK：专有，从自己的合法安装取得。
- 游戏数据：FromSoftware / BANDAI NAMCO。
