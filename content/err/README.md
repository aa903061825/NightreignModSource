# ERR 法术、祷告与消耗品

本组用已经移植过早期批次的底包。准备自有的 NR、ER 与 ERR 2.2.9.6 参数和解包资源，依 [PortKit](../../tools/EldenNR-PortKit/) 配置 `ER_GAME` 和 `WEAPONPORT_SOURCE_ROOT`。动作与资源处理用 [BinderMergeTool](../../tools/BinderMergeTool/)、[TaeSourceAdapter](../../tools/EldenNR-TaeSourceAdapter/)、TaeMergeTool、HKLib、HavokGraphMergeTool、EldenNR-HavokExactCmsgRouteTool、[HksSemanticAdapter](../../tools/HksSemanticAdapter/) 与 [FxrAdapter](../../tools/EldenNR-FxrAdapter/)。第三方依赖与许可见 [工具说明](../../tools/)。

## 六项法术和祷告

进入 `spells/`。以下每步用 `py -3 -X utf8 <脚本名>`。`base/` 要有前一批的 Magic 12210000、12210001、法器池、动作与 HKS 分派函数。`local_batch.py` 让 PortKit 从这个目录找输入。`batch.json` 是批次前缀和池起点，`ranges.json` 是此次选用的私有 ID 区间，换底先检查空位。

1. 用 PortKit 的 `closure` 导出 ERR 来源关系到 `closure.json`。`analyze_closure.py` 对照 ER 和 NR 的行、动作成员，写 `er-vanilla-closure.json`。`build_params_fxr_audio.py` 里的 `SPELLS_SPEC` 和各映射表给出来源与目标编号。
2. 准备 `inspect/spells6-magictable.json`，每项为表 ID 与含 magicId 的字段对象组成的二元数组。`build_params_fxr_audio.py` 读取数值、前置池和特效及声音库，生成 `param-rows-final.json`、`idmap.json`、`fxr/` 和 `audio/`。它会更新本地 `batch.json` 中的音频来源。`fix_param_rows.py` 按参数定义对齐字段，`apply_v2_params.py` 恢复引力球弹道并调整费用。`build_v3_balance_rows.py` 为已有 18 项生成 `balance-param-rows.json`。最后运行 `apply_v4_fixes.py`，补小黄金树自疗、王之疗愈队友目标及循环净化。
3. 自行准备 `inspect/hkx-availability.json`（按组列出来源容器）、`base-tae/` 的 411、413、434、520 组及 `source-tae/` 的 411、527、528 组。对应事件用 TaeEventDump 导出为 `base-a组号-events.json` 和 `source-a组号-events.json`。`build_actions_and_runtime.py` 生成 `actions/` 的 HKX、六组私有 TAE 和 `runtime/` 的行为图配方。`update_hks_v2.py` 读取底包 HKS，生成函数改动、预览及分派检查，含米丽安的位移朝向。
4. 用 PortKit 导出底包 `inspect/nr-item-<语言>.json`，准备来源与接收端的菜单布局、TPF、知识图和消息包。`build_display_and_assemble.py` 合并简中、繁中、英文 FMG，生成图标操作并汇总 `effects.json`。按清单分别应用参数、图集、动作、行为、特效和声音。

## 十五种大壶

回到本页目录，将四组参数放入 `inputs/{base,nr,er,err}/regulation.bin`。`base` 是对应新增前的有效底包，`nr` 是同版原版。`lib/pr.py` 通过 PortRead 和 WitchyBND 的 Defs 读取，保留有重复 ID 的掉落项。

1. `py -3 hefty/chains.py` 打印壶与对应小壶的子弹、攻击和异常链。先导出 `hefty/fxr/refs.json`（以 FXR 编号索引的存在性和格式标识）及 `fxr/lists/` 中的成员清单。来源为 ERR 的 commoneffects、dlc01、dlc02 和 NR 的 commoneffects、dlc01、c0000。使用脚本列出的文件名，保留可读的本地容器路径。
2. `hefty/fxrconv.py` 转换私有特效和模型，写 `fxr/work/fxr/mapping.json`。`hefty/mist.py` 调用 `hefty/fxr/mist.mjs` 分离延时雾气，写 `fxr/mist/built.json`。两者还需底包的 matbin、来源与原版效果容器。
3. `hefty/params.py` 用 `scaling.py` 对照能力值 50 时大小壶的补正比例，使用 [GameplayFixes](../../native/GameplayFixes/) 的异常约定，写 `rows.json`、`ids.json`、`design.json`，覆盖学者一至三级。`drops.py` 和 `shop.py` 读设计与底表，分别写掉落和商人行。
4. `hefty/assets.py` 读 `hefty/text/` 下按 base、er、err 和语言导出的 FMG、图集与知识图，写 `hefty/assets/`。`hefty/audio.py` 依特效声音引用生成 `hefty/audio/`。最后执行 `hefty/assemble.py` 汇总 `hefty/effects.json`。

另有两个可独立阅读的源码补丁。`items/patch_gf_arrowoffset.py <旧版GameplayFixes源码目录> [构建脚本]` 接入箭矢偏移模块，`items/tree_grease_kgoods.py <RelicItems.inc副本>` 把九种油脂加入携带列表。均以尚未包含相应改动的源码副本为输入，原地写回。
