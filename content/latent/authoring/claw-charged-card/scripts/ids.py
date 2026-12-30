"""One place for every id of the card 【追踪者】追斩蓄势. SpEffect rows stay below 2^24 (HKS numbers are float32)."""
CARD = 8974240; FLAG = 19532500                      # goods / PermanentBuff / AttachEffect / SpEffect; inclusion flag of its pool rows
SHARED = 8974242                                      # 黑月大剑 or 凝望指头 is the one striking: two weapons share a variation with another one
HAS, HAS2 = 31960, 31961                             # stateInfo of CARD / SHARED: what the clips' events ask for
VFX0 = 8974243                                       # SpEffectVfxParam rows of the looks
LOOK0 = 8974250                                      # looks: SpEffect and the bullet that puts it on, same number
ATK0 = 8974270                                       # hit rows
HIT = 20                                             # table 6 suffixes: judge 6020 ...
CLIPS = {500025: ('FookShotAdditionalAttackCharge', 'a900_500020'), 500026: ('FookShotAdditionalAttackChargePull', 'a900_500021'), 500027: ('WylderWolfFlameCharge', 'a900_500020')}   # a318 action -> state, clip
# every weapon with a charged heavy of its own: judge suffix -> (dummy, needs SHARED), then variation -> native behaviour row (its bullet, category)
#   80 = 0.77 m in front, 1.17 m up; 94 = 1 m in front on the ground; 230 = 0.69 m; 11 = under him: all fixed to the body, they look forward. 121 = the blade
SLOT = {21: (80, 0), 22: (94, 0), 23: (80, 0), 24: (94, 0), 25: (11, 0), 26: (230, 0), 27: (121, 0), 28: (230, 0), 29: (80, 1), 31: (94, 1), 32: (230, 1)}
SHOT = {21: {301: 700000082, 310: 800000893, 314: 900314707, 914: 700000194, 1602: 301602799, 1720: 101720105, 15900: 115900131},
        22: {6751: 106751106, 9510: 309510902, 1115: 700000661, 1202: 301202902, 1504: 800000940},
        23: {15900: 115900132}, 24: {1115: 700000662}, 25: {403: 100403005, 903: 100903960}, 26: {810: 100810263}, 27: {15600: 115600970},
        29: {9932: 600000964}, 31: {2301: 900000300}}
# what the native clip plays besides the bullet: variation -> (name, sound, [(effect, dummy)]); put on by a bullet of suffix 28 (32 for the shared one)
LOOK = {301: ('暗月大剑', 450069, []), 310: ('神躯化剑', 450785, []), 403: ('遗迹大剑', 102606320, []), 810: ('蒙葛特的咒剑', 523773, [(8100608, 230)]), 914: ('白钢刀', 450069, []),
        1115: ('玛莉卡的石槌', 450571, [(9800005, 80), (9800008, 80), (9800009, 80)]), 1504: ('葛瑞克的王斧', 450370, []), 6751: ('永罚大剑', -1, [(985137, 121), (420650530, 121), (621306, 121)]),
        9510: ('玛利喀斯的黑剑', 542040, [(73400003, 80), (73400024, 900), (73400006, 900)]), 2301: ('凝望指头', 450455, [])}
