# 潜在能力卡池

用 [PortRead](../../../tools/EldenNR-PortKit/PortRead/) 从本地参数导出 `ItemTableParam` 和 `EquipParamGoods`，保留池中全部同号行及道具稀有度。英雄限制、紫金球池和权重取自该导出，分类和常驻能力值卡编号取自 `categories.json`。

```powershell
py -3 pools.py tables.json
py -3 cards.py
py -3 gen_deck.py
```

`out` 下的 `yongye_deck.generated.h` 用于 Abyss，`DeckCards.generated.h` 用于 RoguelikeCore。生成过程还会列出各英雄可移出的卡片数。
