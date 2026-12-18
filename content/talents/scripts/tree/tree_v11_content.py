import re

ATTR_MAX = 10


class N:   # a node
    def __init__(self, name, eff, src='n', v='', ranks=1, cost=1, icon=None, tier=False, key=False):
        self.name, self.eff, self.src, self.v, self.ranks, self.cost, self.icon = name, eff, src, v, ranks, cost, icon
        self.tier, self.key, self.attr, self.choice, self.kids = tier, key, False, None, []

    def to(self, *kids):
        self.kids.extend(kids)
        return self


class X(list):   # siblings that shut each other
    def __init__(self, *nodes):
        super().__init__(nodes)


def T(name, eff, src, v, ranks, icon=None, cost=1):   # tiered: each level is the next tier of one effect
    return N(name, eff, src, v, ranks, cost, icon, tier=ranks > 1)


def K(name, eff, src='n', v='', icon=None, cost=3):   # a capstone
    return N(name, eff, src, v, 1, cost, icon, key=True)


class O:   # one option of a 自选 node
    def __init__(self, name, eff, src='n', cost=1, icon=None, v=''):
        self.name, self.eff, self.src, self.cost, self.icon, self.v = name, eff, src, cost, icon, v


def C(name, eff, opts, multi=True, icon=None, kind=None, v=''):   # a 自选 node: a list of variants of one effect
    n = N(name, eff, '', v, 1, 0, icon)
    n.choice = (kind or ('multi' if multi else 'single'), opts)
    return n

class Lane:   # a 流派 (通用) or a named direction (英雄)
    def __init__(self, name, head):
        self.name, self.head = name, head


def hero_icon(tok, h):   # the hero's own art ('U', 'U~v', 'T', 'E') named for hero h, so it shows the same in any tree
    m = re.fullmatch(r'([TUE])(~[a-z])?', tok or '')
    return f'{m.group(1)}{h}{m.group(2) or ""}' if m else tok


from collections import namedtuple
Hero = namedtuple("Hero", "name weapon weapon_icon skill passive ult0")
HEROES = [
    Hero('追踪者', '大剑', 'M40052', ('钩爪射击', '能射出钩爪拉近敌人，或是让自己快速移动'), ('第六感', '仅限一次，在生死关头时能回避危机'), ('袭击桩柱', '能伴随爆炸打出铁柱，使出强力一击')),
    Hero('守护者', '戟和大盾', 'M40077', ('旋风', '能拍动背上的翅膀引发气流，刮起向上吹的风'), ('强力防御', '踏地之后架稳盾牌，进行更稳固的防御'), ('救世展翼', '能跳至空中，急速俯冲之后，朝周围张开防御阵')),
    Hero('铁之眼', '弓', 'M40068', ('标记', '能用特殊的匕首伤害敌人，制造出弱点'), ('观察入微', '通过优秀的洞察力，增加从敌人身上找到的道具'), ('穿杨一箭', '能射出超越音速、无从抵御的强力一箭')),
    Hero('女爵', '短剑', 'M40050', ('重演', '能对着周围的敌人，再次上演最近做过的行动'), ('优雅身段', '攻击与闪避动作变得更有效率，能够连续做出闪避动作'), ('落幕之章', '和周围我方人物一同隐藏身影，骗过敌人的眼睛')),
    Hero('无赖', '大斧', 'M40058', ('反击', '摆出架式之后，再痛快地殴打'), ('好胜心', '如果受到损伤，会强化技艺。此外，血量大幅降低时，能提升攻击力'), ('图腾碑石', '能将守墓者凿刀插入地面，唤出巨大墓碑')),
    Hero('复仇者', '钩爪和圣印记', 'M40079', ('召唤灵魂', '能演奏里拉琴，唤出家人一起战斗'), ('死灵术', '能将打败的敌人化作死灵，召唤出来成为我方人物'), ('不死行军', '能释放复仇的哀叹，连同周围的我方人物变为不死状态')),
    Hero('隐士', '手杖和短剑', 'M40066', ('混合魔法', '能收集目标的属性痕，再释放依属性而变化的混合魔法'), ('驾驭元素', '能看见属性痕，收集属性痕后能恢复专注值'), ('血魂歌', '能释放秘藏的鲜血箴言，让周围的敌人印上鲜血烙印')),
    Hero('执行者', '刀', 'M40073', ('妖刀', '能拔出妖刀，利用“拨开攻击”，让敌人的攻击失效'), ('不屈', '从异常状态恢复时，能获得活性效果'), ('熔炉百相之兽', '能变成初始野兽的模样')),
    Hero('学者', '刺剑', 'M40071', ('探索', '使用单眼镜观察目标，记录特性。分析结果会化为灵符号，带来各种效果'), ('携物知识', '能增加使用道具的携带数，并且会根据使用次数多寡，阶段性强化效果'), ('共感术', '抛撒禁书的纸页，让纸页连结周遭，将伤害转换、散播出去')),
    Hero('送葬者', '槌', 'M40055', ('恍惚', '对自己放血，唤起不祥的力量'), ('感知力量', '其他人发动绝招时，自己可以发动绝招。不需要绝招量表'), ('不祥一击', '从身体取出异形骨头，骨头会迅速移动至目标，贯穿其身体')),
]
