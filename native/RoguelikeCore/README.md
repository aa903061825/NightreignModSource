# RoguelikeCore

玩法 DLL 包含学者学习、个人奖励、遗物、任务与角色效果。深渊用它提供的接口管理旗标、局内奖励和黄金种子。实现位于 `source/` 和 `bundle/providers/scholar/`，共用接口和头文件在 `api/`、`common/`。

扩展接口见 [EldenNR_PackApiV1.h](api/EldenNR_PackApiV1.h)。卡片、任务、字体及回调由 Core 管理，深渊通过 `PackHost.h` 读取。

## 构建与自测

使用 Windows x64、PowerShell 7.2+、VS 2022 的 C++ 桌面开发工具、Windows SDK 和 Python 3.10+。在本目录执行以下命令。

```powershell
pwsh -NoProfile -File .\bundle\Build-RoguelikeCore.ps1 -OutputDirectory .\build
```

脚本用 vswhere 和 VS 开发环境选择 MSVC、Windows SDK，优先使用 `py -3`，其次使用 `python`。可用 `-Python` 指定 python.exe。输出目录若已有 DLL，请选择新目录。

生成 `build/NightreignRoguelikeCore.dll` 后自动运行自测，并核对导出表及编译器实际读取的源码。结果见 `build/selftest.log` 和 `build/core-isolation.json`。构建与自测不需要游戏文件。运行时需要匹配的游戏版本与 MOD 参数，联机兼容逻辑按需识别外部 `nrsc.dll`。

更换基础参数时，用 `py -3 scripts/stock-ids.py <本地参数目录>` 更新编号冲突表。输入为加入扩展包之前的 EquipParamGoods、SpEffectParam 和 ItemTableParam 三个 .param 文件。

## 来源与许可

原创代码采用 MIT。源树包含玩法所需的编号与布局头。深渊桥接的来源见 [第三方声明](THIRD_PARTY_NOTICES.txt)。无缝联机模块由其作者单独提供。
