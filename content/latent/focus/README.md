# 潜在能力倾向

在本目录用 Python 3.10+ 运行 `py -3 generate.py tables.json`。分类位和显示顺序见 `categories.json`，卡名取自深渊训练场目录。`out/yongye_lean.generated.h` 供 Abyss 使用，`out/StylePick.generated.h` 供 RoguelikeCore 使用。

本地 PortRead 导出的 `tables.json` 需含以下两张表。

- `ItemTableParam` 的 4200200、4200220、4200300、4200600、4200680、16511001 和 16511002，保留所有同号行和 `itemId`、`itemCategory`、`chanceWeight`、`onlyForClass`。
- `EquipParamGoods` 的对应道具及 `rarity`。
