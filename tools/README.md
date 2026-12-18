# 黑夜君临移植与编辑工具

从下方索引选择工具。各目录的 README 给出编译命令和所需输入。示例中的配置、游戏文件与输出目录需换成自己的路径。请将输出写到新的工作目录。

本项目代码采用 MIT。第三方工程、游戏、解包材料、其他 MOD、导出表、原始脚本、音频和模型由使用者自行准备。各依赖按其原许可使用，补丁随附的许可证适用于对应上游。合并或分发含 GPL 依赖的程序时须遵守相应条款。

## 环境

- Windows x64，PowerShell 7。以下路径相对本目录，脚本里的 `projectRoot` 指向本目录上一级。保留各工具的目录名。源数据示例位于上一级的 `inputs`，临时工作目录为上一级的 `work`。
- .NET 8 SDK 用于大多数 C# 工程。Smithbox 系列的三个工程用 .NET 10 SDK。HKLib 子工程面向 .NET 7，允许 NuGet 还原引用包。这里以 Release 构建，脚本从对应工程的 `bin/Release/net8.0` 或 `net10.0` 读取输出。
- Python 3.11 以上，按模块安装需要的库。Wwise 的 yonder 至少需要 3.12。SkillPort 部分录制脚本调用 `py -3.11`。测试可用 `python -m pip install pytest`，需隔离工作区的测试请把 `ELDENNR_TEST_WORK` 指向新建的临时目录。
- Node 24，在本目录执行 `npm install --no-save --package-lock=false @cccode/fxr@32.1.0`。若要录制预览，一起安装 `playwright`，运行 `npx playwright install chromium` 或设置 `CHROME_PATH`。FFmpeg 放在 PATH。
- 原生辅助模块用 Visual Studio 2022 C++ Build Tools、Windows SDK 和 MSVC x64。部分脚本调用 `python`，部分调用 `py -3`，两者都需要能导入相应库。

## 依赖与放置位置

按需准备。Git 版本取括号中的提交，先检出指定版本，再应用下文的本地改动。目录名 `deps` 指本目录下的依赖目录。

| 来源和版本 | 许可 | 放置位置及用途 |
| --- | --- | --- |
| [WitchyBND](https://github.com/ividyon/WitchyBND) 3.0.1.0，源码 3e03b31249ce7786078d4432ab02a2ed1ca593c2 | GPL-3.0，随附数据各依原条款 | `WitchyBND-3.0.1.0/Assets/Paramdex/{ER,NR}/{Defs,Meta}`。二进制发行目录和下行的库源码分别准备。 |
| [SoulsFormatsNEXT](https://github.com/soulsmods/SoulsFormatsNEXT/tree/4c5e69532a796c0852f435078fbc13e6a9556660) 4c5e69532a796c0852f435078fbc13e6a9556660 | [GPL-3.0](patches/SoulsFormats.LICENSE) | `deps/SoulsFormats/SoulsFormats/SoulsFormats.csproj`，应用补丁后供参数、TAE、容器、模型和材质工具使用。 |
| [HKLib](https://github.com/The12thAvenger/HKLib/tree/ac40bc9915d8caff0df154c2b9a79656dfca1d77) ac40bc9915d8caff0df154c2b9a79656dfca1d77 | [MIT](patches/HKLib.LICENSE) | `deps/HKLib` 下保留 HKLib、HKLib.Reflection、HKLib.Serialization 三个子工程和 Res。补丁含选择器、内嵌类型及 CLI 调整。 |
| [HKLib.CLI 发行页](https://github.com/The12thAvenger/HKLib/releases) 本地目录标作 0.13，NR 发行标签为 v0.1.3-NR | 未确认本地整包许可及与标签的对应关系 | `HKLib.CLI-0.13/HKLib.CLI.exe` 和同目录完整依赖，`Res` 中须有 HavokTypeRegistry20180100.xml 及带 _Nightreign 后缀的 XML。两种游戏分别使用对应注册表。 |
| [Smithbox 2.2.4](https://github.com/vawser/Smithbox/tree/1b46d2c9f82d1c3635ff7c12c526e05a8ba4208f) 1b46d2c9f82d1c3635ff7c12c526e05a8ba4208f | MIT，独立子库另计 | 完整检出至 `Nightreign-Regulation-CLI/upstream/Smithbox`，包括 Andre.Formats/bhd5_decrypt_rust.dll。目录索引另读 `Smithbox-2.2.4/win-x64/Assets/PARAM/{ER,NR}/Defs`。 |
| [FbxImporter](https://github.com/The12thAvenger/FbxImporter/tree/db2f36b470f80d4233dbd1436f13ad894ae2228a) db2f36b470f80d4233dbd1436f13ad894ae2228a | 未见根许可 | `deps/FbxImporter/SoulsAssetPipeline/Animation/HKX/SplineCompressedAnimation.cs` 供 AssetReader 编译时链接。 |
| [CCCode FXR](https://github.com/EvenTorset/fxr) 32.1.0，源码 f39b29947641773b905c8236827adb4690d282d5 | Unlicense | npm 包安装到 `node_modules/@cccode/fxr`。从源码构建时可另放 `CCCode-FXR` 并运行 `node EldenNR-FxrAdapter/Build-LocalLibrary.mjs`。 |
| [DarkScript3](https://github.com/AinTunez/DarkScript3/tree/733f024253930b70db8e3d0039c4b53b6ee0a2d4) 733f024253930b70db8e3d0039c4b53b6ee0a2d4 | 未见根许可 | `DarkScript3`，保留 `DarkScript3/Resources/nr-common.emedf.json` 所在的内层工程。使用原有 /cmd 入口。 |
| [AinTunez/SoulsFormats](https://github.com/AinTunez/SoulsFormats/tree/3d51bddee27f4bd80c965d753ec2f9a4fe8ca659) 3d51bddee27f4bd80c965d753ec2f9a4fe8ca659 和 [SoapstoneLib](https://github.com/soulsmods/SoapstoneLib/tree/8bcb62485b3c9d146830f71577eec870639af686) 8bcb62485b3c9d146830f71577eec870639af686 | 前者未核实，后者 MIT | DarkScript3 分别从 `DarkScript3/SoulsFormats` 子模块和 `SoapstoneLib` 读取。 |
| [ESDLang](https://github.com/thefifthmatt/ESDLang/tree/9fa7fa90849a662b36839f077e321a02f9e992f4) 9fa7fa90849a662b36839f077e321a02f9e992f4 | Script 为 Apache-2.0，所需的其他目录未确认许可 | 上游检出到 `deps/ESDLang`。本地工程在 `ESDLang/LocalCli`。 |
| [DSLuaDecompiler](https://github.com/katalash/DSLuaDecompiler/tree/c27340ab1b898a584748dc7e43a516cc1f1684f6) c27340ab1b898a584748dc7e43a516cc1f1684f6、[Lua](https://www.lua.org/ftp/) 5.0.3 | 项目为 MIT，Lua 为 MIT，原生库另核 | 回调测试用 `DSLuaDecompiler/LuaCompiler/LuaNative/lua502.dll`，AI 编译器用 `EldenNR-LuaAI/vendor/lua-5.0.3`。 |
| [yonder](https://github.com/ndahn/yonder/releases) 1.5.2 | GPL-3.0-or-later | `WwiseEventPort/vendor/yonder-1.5.2`，在目标 Python 环境安装其依赖。 |
| [rewwise](https://github.com/vswarte/rewwise/releases)、[vgmstream](https://github.com/vgmstream/vgmstream/releases) r2117 | rewwise 本地修订及许可未核实，vgmstream 见 COPYING 和各解码器条款 | `WwiseEventPort/bin/bnk2json.exe`，解码命令放 PATH。衍生的专用编解码器未附，限制见声音模块。 |
| [Nuxe](https://github.com/JKAnderson/Nuxe) 1.2.0、[UXM-Selective-Unpack](https://github.com/Nordgaren/UXM-Selective-Unpack) 未固定提交 | Nuxe 源码 GPL-3.0，BinderKeys 另有 Apache 条款，UXM 以对应版本许可为准 | 自备归档索引和匹配的 PEM。目录审计从 `Nuxe-1.2.0/Nuxe 1.2.0/res/BinderKeys/{EldenRing_PC,EldenRingNightreign_PC}/{Key,Hash}` 读取。 |
| [MinHook](https://github.com/TsudaKageyu/minhook)，本地快照未标提交 | BSD 类，保留 LICENSE.txt | `deps/minhook/{include,src}`，原生辅助模块通过相对路径引用。 |
| [DXC](https://github.com/microsoft/DirectXShaderCompiler)、[Unity Crunch](https://github.com/Unity-Technologies/crunch)、[FFmpeg](https://ffmpeg.org/download.html) | SDK 或独立构建许可，版本未固定 | DXC 由请求中的 SDK 目录或 --dxc 指定，Crunch 由 -HeaderDirectory 指定，FFmpeg 从 PATH 读取。 |
| [BCnEncoder.Net 2.3.0](https://www.nuget.org/packages/BCnEncoder.Net/2.3.0)、[BouncyCastle.Cryptography 2.6.2](https://www.nuget.org/packages/BouncyCastle.Cryptography/2.6.2)、[ZstdNet 1.4.5](https://www.nuget.org/packages/ZstdNet/1.4.5) | MIT 或 Unlicense、MIT、包内 BSD 声明 | NuGet 自动还原。Smithbox 相关版本约束见 [CLI 声明](Nightreign-Regulation-CLI/THIRD-PARTY-NOTICES.md)。 |

Oodle 与 Havok SDK 是专有依赖。处理相应 DCX 时从自己的合法安装准备 `deps/oo2core_9_win64.dll`，在构建前放好即可复制到使用它的输出目录。部分脚本直接加载 BinderMergeTool 的输出目录。自备授权 Havok SDK 的步骤见 [HavokAnimationMirror](HavokAnimationMirror/README.md)。TAE 模板、HKX、骨架、compendium、HKS 原稿和第三方作品的导出数据都需本地提供。

## 应用本地修改

在本目录运行需要的命令。只对刚检出的指定版本执行一次。前两项是独立的 Git 补丁。后两项为本项目的配置调整脚本，直接编辑使用者提供的本地检出，不包含未授权上游源码。

```powershell
git -C deps/SoulsFormats apply ../../patches/SoulsFormats.patch
git -C deps/HKLib apply ../../patches/HKLib.patch
python patches/adjust.py ESDLang deps/ESDLang
python patches/adjust.py DarkScript3 DarkScript3
dotnet build DarkScript3/DarkScript3/DarkScript3.csproj -c Release
```

DarkScript3 的调整限于目标框架、资源警告设置和子模块引用。ESDLang 的调整移除未使用的 MSBAC6.Event 静态导入。常用的离线命令为 `DarkScript3.exe /cmd -decompile -game nr -indir INPUT -outdir OUTPUT -force`。编译时将 -decompile 换为 -compile。输入和输出目录请分开。

## 工具索引

### 参数与移植规划

- [InspectParamRows](InspectParamRows/README.md)　按表名、行号和字段导出参数
- [PatchParamCells](PatchParamCells/README.md)　按计划修改参数单元格并生成核对报告
- [CrossCopyParamRow](CrossCopyParamRow/README.md)　跨参数文件复制选定行
- [ParamTypedRemapTool](ParamTypedRemapTool/README.md)　依据字段类型修订参数引用
- [Nightreign-Regulation-CLI](Nightreign-Regulation-CLI/README.md)　检查、导出和写入 NR 参数
- [EldenNR-ParamNearestMatcher](EldenNR-ParamNearestMatcher/README.md)　按字段差异查找最接近的目标行
- [EldenNR-NativeTableAdapter](EldenNR-NativeTableAdapter/README.md)　校验与扩充原生质变表
- [EldenNR-PortKit](EldenNR-PortKit/README.md)　分析引用闭包、设计 ID 映射并校验移植结果
- [ERR-Port-Catalog](ERR-Port-Catalog/README.md)　从自备资源生成 ERR 分类索引与对照页面
- [ERRWeaponPort](ERRWeaponPort/README.md)　审计武器清单、参数闭包和变体权重
- [EldenNR-Port-Experience](EldenNR-Port-Experience/README.md)　按对象、症状或关键字查询本地移植案例

### 事件、地图与脚本

- [EldenNR-ComponentReplay](EldenNR-ComponentReplay/README.md)　提供参数、事件、HKS、TAE、容器和 Wwise 适配器
- [EldenNR-FiveHero-ComponentKit](EldenNR-FiveHero-ComponentKit/README.md)　三方合并 EMEVD、FMG 与 Havok 行为图
- [EldenNR-Atlas](EldenNR-Atlas/README.md)　导出地图、角色与动作供离线查看
- [EldenNR-MapEnemyPlacementTool](EldenNR-MapEnemyPlacementTool/README.md)　编辑地图敌人生成器和事件标记
- [ESDLang](ESDLang/README.md)　用本地 CLI 检查、编辑或新建 ESD 对话状态
- [EldenNR-LuaAI](EldenNR-LuaAI/README.md)　编译 Lua 5.0 AI 脚本并注册到容器
- [HksSemanticAdapter](HksSemanticAdapter/README.md)　解析 HKS 函数、编号和调用关系，校验调度逻辑
- [FmgRowInventory](FmgRowInventory/README.md)　列出消息容器中的 FMG 文本行

### 动作与 TAE

- [TaeAudit](TaeAudit/README.md)　检查动作引用和 HKX 依赖是否闭合
- [TaeEventDump](TaeEventDump/README.md)　按动作导出 TAE 事件 JSON
- [TaeEventPatch](TaeEventPatch/README.md)　按计划删除、复制或修订 TAE 事件
- [TaeExactEventEditTool](TaeExactEventEditTool/README.md)　按精确位置和参数布局编辑动作事件
- [TaeTimeActVariableRemap](TaeTimeActVariableRemap/README.md)　重映射 TimeAct 事件变量
- [TaeMergeTool](TaeMergeTool/README.md)　合并动作、事件组和时间轴
- [EldenNR-TaeSourceAdapter](EldenNR-TaeSourceAdapter/README.md)　按计划追加动作并修订 TAE 引用
- [EldenNR-SpellActionTool](EldenNR-SpellActionTool/README.md)　检查和修改法术动作的事件绑定
- [EldenNR-TaeEventDumpTool](EldenNR-TaeEventDumpTool/README.md)　从动作文件或容器提取事件和参数
- [EldenNR-TaeSoundIndexTool](EldenNR-TaeSoundIndexTool/README.md)　按动作建立声音事件索引
- [EldenNR-TaeTurnTool](EldenNR-TaeTurnTool/README.md)　读取和编辑动作转向窗口
- [EldenNR-GlyphPlayerTurnPatchTool](EldenNR-GlyphPlayerTurnPatchTool/README.md)　用参考动作修订字形施法转向
- [EldenNR-GlyphTaePatchTool](EldenNR-GlyphTaePatchTool/README.md)　移植字形施法的动作事件

### 行为图与动画

- [HavokGraphMergeTool](HavokGraphMergeTool/README.md)　检查和合并 Havok 节点、状态和转换
- [EldenNR-HavokCmsgInspector](EldenNR-HavokCmsgInspector/README.md)　查询行为图的事件、节点和变量
- [EldenNR-HavokBoundCmsgRouteTool](EldenNR-HavokBoundCmsgRouteTool/README.md)　按现有绑定建立动画消息路由
- [EldenNR-HavokExactCmsgCorePatchTool](EldenNR-HavokExactCmsgCorePatchTool/README.md)　按精确定位规则修订动作消息核心节点
- [EldenNR-HavokExactCmsgRouteTool](EldenNR-HavokExactCmsgRouteTool/README.md)　精确编辑动画消息路由、片段速度和选择器
- [EldenNR-HavokMagicClipPatchTool](EldenNR-HavokMagicClipPatchTool/README.md)　为施法动作替换或追加图内片段
- [EldenNR-GoldenCruxBindingPatchTool](EldenNR-GoldenCruxBindingPatchTool/README.md)　修订技能片段的行为绑定
- [EldenNR-HavokSelectorOptions](EldenNR-HavokSelectorOptions/README.md)　压缩行为图选择器并校验变量和请求路由
- [HavokAnimationMirror](HavokAnimationMirror/README.md)　镜像、剪切和拼接动画，导入 Unity 变换轨道
- [EldenNR-ERR-CastVisual-Port](EldenNR-ERR-CastVisual-Port/README.md)　转换施法动画片段与 FXR 资源引用

### 容器、模型与贴图

- [SelectiveBhdExtract](SelectiveBhdExtract/README.md)　按路径筛选并提取归档成员
- [BinderMergeTool](BinderMergeTool/README.md)　按成员身份合并、提取和复查 Binder
- [EldenNR-Bnd4EntryReplaceTool](EldenNR-Bnd4EntryReplaceTool/README.md)　精确替换指定名称后缀的 BND4 成员
- [EldenNR-Bnd4ExactMemberSyncTool](EldenNR-Bnd4ExactMemberSyncTool/README.md)　按策略同步两个 BND4 的选定成员
- [FlverMergeTool](FlverMergeTool/README.md)　写入特效几何、武器模型、材质和挂点
- [FlverGxmdPatchTool](FlverGxmdPatchTool/README.md)　核对并修订 FLVER 材质的 GXMD 数据
- [TpfMergeTool](TpfMergeTool/README.md)　合并 TPF、调整分辨率和纹理编码
- [TpfTextureLocator](TpfTextureLocator/README.md)　在资源包中按贴图名定位 TPF 成员
- [LayoutAtlasMergeTool](LayoutAtlasMergeTool/README.md)　合并图集布局并报告冲突
- [EldenNR-MaterialAdapter](EldenNR-MaterialAdapter/README.md)　重绑定 MATBIN 参数、采样器和材质风格

### 特效与离线预览

- [EldenNR-FxrAdapter](EldenNR-FxrAdapter/README.md)　读写 NR FXR，修改字段、颜色、音效与资源编号
- [EldenNR-ShaderAdapter](EldenNR-ShaderAdapter/README.md)　为 Unity 特效处理 DXBC、DXIL、纹理和材质接口
- [EldenNR-VfxViewer](EldenNR-VfxViewer/README.md)　用 AssetReader 读取模型、顶点和动画
- [EldenNR-OfflineRenderer](EldenNR-OfflineRenderer/README.md)　从模型和材质约定准备离线 D3D12 场景

### Unity 与外部动作移植

- [EldenNR-UnityVfxPort](EldenNR-UnityVfxPort/README.md)　将 Unity 粒子、轨迹和材质转换为原生特效
- [EldenNR-SkillPort](EldenNR-SkillPort/README.md)　重定向外部技能动作并构建配套 TAE 和特效

### 声音

- [BnkMergeTool](BnkMergeTool/README.md)　三方合并 Wwise 音频库
- [WwiseEventPort](WwiseEventPort/README.md)　检查和迁移 Wwise 事件、媒体及 HIRC 引用
- [EldenNR-UiSfx](EldenNR-UiSfx/README.md)　处理立体声、检查响度并编解码 μ-law 数据

### 原生效果辅助

- [EldenNR-AilmentLifecycle](EldenNR-AilmentLifecycle/README.md)　生成异常状态生命周期合同并构建原生逻辑
- [EldenNR-CharacterSkillIcons](EldenNR-CharacterSkillIcons/README.md)　校验角色技能图标和 HUD 映射
- [EldenNR-PatternSeedLock](EldenNR-PatternSeedLock/README.md)　测试特定游戏版本的选种逻辑
- [EldenNR-RevenantRecall](EldenNR-RevenantRecall/README.md)　根据目标版本生成召回逻辑的 ABI 并构建独立模块
- [EldenNR-SpellTrace](EldenNR-SpellTrace/README.md)　按效果 ID 生成法术追踪模块
- [EldenNR-TitleArt](EldenNR-TitleArt/README.md)　编译标题画面的显示模块
