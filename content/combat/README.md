# 战斗

[effects](effects/) 记录异常免疫窗口、招式触发间隔和额外效果削韧。原生实现见 [GameplayFixes](../../native/GameplayFixes/modules/) 和 [RoguelikeCore](../../native/RoguelikeCore/source/)。按 [上级说明](../README.md) 用 Python 展开改动。

## 角色与攻击修正

[attack-fixes.json](effects/attack-fixes.json) 包含兽背庇护、开局武器异常、残影战技、连翻重斩、狼袭、护符掉落与攻击分类。新增行从本地表复制，护符权重按同号行和物品条件定位。

脚本改动用于 `c0000.hks`。用 `expand.edit_script` 校验并替换已有函数和片段，新增全局量按 `name = value` 写入，新增函数按顺序追加。动作成员的生成见[天赋](../talents/README.md)和[武器](../weapons/README.md)。
