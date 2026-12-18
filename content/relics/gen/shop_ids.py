# 商店 刷新商品 in each merchant's list, 轮盘券 (5% a shelf, 10..35% with 增加商店出售货物和稀有度). IDs reserved through

# (goods, lineup rows, event flags 91890..91959 against Beta10 EMEVD + the test overlay), next to the shop's own
# counters 91400..91887. Used by build_catalog/emit_cpp (header), build_reg (rows), build_shop_esd (merchant scripts).
SHOP_REFRESH_GOODS = 7500301   # 刷新商品: Core takes it off at once, the merchant reopens the list refreshed
SHOP_COUPON_GOODS = 7500302    # 轮盘券: used from the pouch -> marker SpEffect -> one free 命运轮盘 spin
# RelicShop.inc kFam order: normal deep rare deeprare hollow deephollow legend final (0 = no row)
SHOP_ENTRY_ROW = [21470, 26239, 30096, 35596, 40096, 45596, 4700, 2709]
SHOP_COUPON_ROW = [21471, 26240, 30097, 35597, 40097, 45597, 0, 0]   # 4701 / 2710 reserved, unused (金武器／出击末尾 sell none)
SHOP_COUPON_COUNTER = [91890, 91900, 91910]   # 8-bit sold counters by merchant kind 普通 / 稀有村落 / 大空洞 (深夜 shares, as the game does)
SHOP_ENTRY_COUNTER = 91920                     # 8-bit, all families: one 刷新商品 per list
SHOP_FLAG_ASK, SHOP_FLAG_CLOSED = 91950, 91951 # Core: refresh bought -> ESD: list closed -> Core refreshes, clears both -> ESD reopens

# (m00_00_00_00 t000001000, gen/build_grace_esd.py) raises this on every press of the grace button (levelling or not); Core
# (RelicBuffs.inc Grace) clears it. Same reserved block 91890..91959.
GRACE_FLAG = 91952
SHOP_COUPON_PRICE, SHOP_COUPON_STOCK = 33333, 3
SHOP_TEMPLATE_ROW = 2708   # the 命运轮盘 ticket row (goods, Final Merchant): both new rows are clones of it

# 营地商店 uses the rare village or crater merchant. Rows stay hidden until Core rolls a grease for each batch in kFam order.

SHOP_GREASE_ROW = [[21472, 21473], [26472, 26473], [32394, 32395, 32396, 32397], [37394, 37395, 37396, 37397],
                   [42485, 42486, 42487, 42488], [47485, 47486, 47487, 47488], [], [2711, 2712]]
SHOP_GREASE_GOODS = [1400, 1410, 1420, 1430, 1440, 1450, 1460, 1470, 1480, 1490, 1690]   # 火 雷 魔力 圣 出血 催眠 中毒 结冰 伤龙 腐败 坚盾

# Appended: build_reg only seeds the hidden rows from [0..3], so the regulation does not change.
SHOP_GREASE_GOODS += [2001400, 2001410, 2001420, 2001430, 2001450, 2001480, 2001600, 1380, 1390]
SHOP_GREASE_TEMPLATE_ROW = 30006   # 稀有村落 伤龙油脂: 2,400 runes, no limit, no counter
# the list sorts by unknown_3c (group),
# then unknown_2c. The template's group 1010 is the rare merchants' consumables (火壶 1, 飞刀 2, 暖石／伤龙油脂 3); the normal
# merchants' is 3010, the final merchant's 2010, so the grease rows sat above everything there. Sort 3 stays (next to 暖石).
SHOP_GREASE_GROUP = [3010, 3010, 1010, 1010, 1010, 1010, 0, 2010]   # kFam order
# 一掷千金 a 命运轮盘 ticket row (clone of 2708: 0 runes, no limit, no counter) in every
# merchant's list, hidden; Core shows it while the core relic engine 一掷千金 is on (the ticket opens the wheel, Core charges each
# spin). Use kFam order. The final merchant sells 2708 itself. Slot 4701 is reserved.
SHOP_WHEEL_ROW = [21474, 26474, 32398, 37398, 42489, 47489, 4701, 0]
