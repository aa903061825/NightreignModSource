# 遗物、效果与商店

品阶和叠加方式决定如何分配效果行。以手持武器降低精力消耗为例，`NF-7330000` 保留攻击加成，生成器另从 6850600 复制三行，消耗倍率为 0.95、0.90、0.85。[RoguelikeCore](../../native/RoguelikeCore/source/) 按左右手武器类别和件数选行。`RelicSystem.h`、`RelicEngine.inc`、`RelicCurse.inc`、`RelicRunSave.inc` 负责装备、诅咒及本局保存。

1. `py -3 design/build_r21.py` 使用标准库即可运行。`families.json` 给出基础系列、品阶和数值轴，`conditions.json` 与 `functions.json` 给出条件和功能摘要，`r21_data.py` 定义新增、合并、移除、数值覆盖与调律。输出 `design/r21-lines.json` 和 `r21-checks.json`。
2. `py -3 gen/build_catalog.py` 读上一步、`design/mapping.json` 的编号和武器分类、自备的 `data/v42-sp-compact.jsonl`（每行 id、name、f）、`data/v48-sp.json`（base、rows）、`data/v48-ae.json`（rows）。后两者按 ID 索引，每行的 f 是字段字典。`data/variant-names.json` 是自行导出的附加效果 ID 到名称的映射。两次导表分别对应早期基准和补齐后续效果的底包，后者同 ID 优先。
3. 目录脚本在同一作用域依次运行 `extras.py`、`shop_ids.py`、`graded.py`、`emit_cpp.py`，后者调用 `line_desc.py`。它们处理额外效果、商店编号、品阶、C++ 表和展示文字。`out/` 包含 `relic_catalog.json`、`reg-config.json`、`hks_ids.json`、`pool-list.md` 及 Core、Abyss 的两份头文件。用 `py -3 gen/check_catalog.py data/sp-ids.json` 对照底包的 SpEffect 行号检查引用。
4. `py -3 gen/build_custom.py` 读取 `data/AttachEffectParam.json`、`Beta7-SpEffectParam-full.json`、`v48-ae.json` 和 `data/item_dlc01-msgbnd-dcx/AttachEffectName{,_dlc01}.fmg.xml`，写两份 custom 头。另运行 `py -3 gen/build_shop_weapons.py` 读 `base/regulation.bin`、`base/msg/zhocn/` 和 `data/shop-weapons/excluded.json`（武器 ID 到质变排除位掩码）。附带的 `singles-v19.json` 固定战技、词条和法术单结果表 ID。输出 `out/shop-weapons.json` 与 `RelicShopWeapons.generated.h`。
5. `py -3 gen/build_reg.py` 汇总效果和商店，合入 `design/markers.json` 的私有效果，调整原生奖励来源与成长。另需 `data/` 下 `v48-ItemLotParam_map.json`、`v48-ShopLineupParam.json`、`v42-AntiqueStandParam.json`、`v52-HeroStatusParam.json`、`v52-ReinforceParamWeapon.json` 和 `x/sp-290014.json`。这些是对应改动前的逐表导出。用 [Nightreign-Regulation-CLI](../../tools/Nightreign-Regulation-CLI/) 对同一底包应用 `reg/full-config.json`。
6. 对话补丁可独立执行。把同版 talkesdbnd 放入 `base/script/talk/`，依次用 `py -3 gen/<脚本名> out/talk`。`build_esd.py` 在已有天赋树入口的 m10 仪式台写入旗标 7434，保留 7448 和 7449 给天赋树。`build_grace_esd.py` 处理 m00 赐福，`build_shop_esd.py` 处理 m60、m37、m53 和 m12 商人刷新与关店。各自输出修改后的容器、请求与回读。使用 [ESDLang](../../tools/ESDLang/) 的 LocalCli。

导表与名称查询还需 [InspectParamRows](../../tools/InspectParamRows/) 和 [PortKit](../../tools/EldenNR-PortKit/)。所有底表、语言文件与第三方依赖自行准备。

## 首击与商店

`first_light.json` 对应轻攻击第一击的六档倍率，依次提高 8%、11%、14%、17%、20%、23%。行名与字段一起更新，见[单项改动](../README.md)。

用 `py -3 gen/make_compat.py <附加效果表池.json> <附加效果表.json> <RelicShopWeapons.generated.h> <输出.h>` 读取 InspectParamRows 导出的 AttachEffectTableParam 和 AttachEffectParam，生成 Core 商店用的 RelicShopAeCompat.generated.h，避免同时抽中兼容编号相同的词条。

强化射击与调律数据在 `design/r21_data.py`。`gen/emit_cpp.py` 用 `design/card_edits.json` 同步卡片文案。强化射击的距离递减只按最高品阶计算。

## 仪式台和训练场

用 [ESDLang](../../tools/ESDLang/) 构建本地命令行工具。`py -3 rite_timeout.py <EldenNR.EsdCli.exe> <原对话包> <新对话包>` 为 `m10_00_00_00.talkesdbnd.dcx` 的成员 70、73 增加超时出口。正常的状态转移保留。
