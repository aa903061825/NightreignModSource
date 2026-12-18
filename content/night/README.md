# 永夜成长与诅咒

层数与成长在 [Abyss 源码](../../native/Abyss/src/) 中按局计算。先看 `yongye_model.h` 的层数模型和 `abyss_tuning.h` 的参数，再看 `deep_night.cpp`、`phase2_param_patch.inc` 和 `abyss_reward_scaling.h` 如何应用成长、强韧与奖励。`abyss_curse.h` 选择诅咒，`curse_param_patch.inc` 根据 `gen/nr/curse_fields.h` 处理字段。部分代码与图标改编自『漫步深渊』，经原作者授权。

以下两项彼此独立，使用 Python 标准库。

- `py -3 curse/patch_curse_row.py <旧版源码副本的src目录>` 在尚未区分两种模式的 Abyss 源文件中加入房主选择、队友勾选、邀请和出发失败提示。它会原地写回列出的六个文件。当前源码已含该逻辑，重新运行会因锚点不符而停止。
- `py -3 gear/make_ops.py <导出目录> <底包的regulation.bin>` 读取 `EquipParamCustomWeapon.json`、`ItemTableParam.json`、`ItemLotParam_enemy.json`。用 [Nightreign-Regulation-CLI](../../tools/Nightreign-Regulation-CLI/) 的 `rows --include-fields` 生成这些文件，随后用 `apply` 把 `gear/ops.json` 写入新文件。该底包应有旧的私有武器载体和镜像表。脚本移除这些行，按 21420012、21420022、21420032 重建三档装备奖励，设置 `unk_16` 低字节为 1，强制第一格带诅咒。换底前先核对两个删除区间是否仍只含这些旧行。
