"""copy_style: non-native texts fail; accepted ported names and native-style texts pass."""
import unittest

import copy_style as cs

# Accepted ERR intrinsic names in shipped ported weapons (text-style inventory ).
ACCEPTED_NAMES = ['永夜之锋', '蛇心', '堕火', '跳跃攻击+', '冲刺攻击+', '战技消耗-', '水银之仪', '小刺',
                  '梅瑟莫信仰', '流纹投掷', '满月秘仪', '黄金律法信仰', '水银之血', '光辉与孤独', '熔炉之力',
                  '净化之躯', '铁砧锻炼', '痛楚', '蛇之余火', '弱小癫火王的庇佑', '塔的秘密宝藏', '圆桌使者',
                  '失窃的命定之死', '光明赐福', '黑暗深邃', '指头之母的庇佑']
ACCEPTED_INFOS = ['周围人物陷入发狂时，恢复专注值', '周围有敌人中毒时，强化自身与战技',
                  '攻击削减敌方精力，并恢复自身精力', '强化跳跃攻击与落下攻击',
                  '提高指头魔法与黄金树祷告造成的损伤\n重攻击命中时，暂时提高魔力属性攻击力']


def levels(issues):
    return [level for level, _ in issues]


class CopyStyleTest(unittest.TestCase):
    def test_n01_v2_affix_names_fail(self):
        for name in ['周围中毒时强化攻击', '周围发狂时强化攻击']:
            self.assertEqual(levels(cs.affix_name(name)), ['FAIL'], name)

    def test_accepted_names_pass(self):
        for name in ACCEPTED_NAMES:
            self.assertEqual(cs.affix_name(name), [], name)

    def test_n01_v2_affix_info_fails_refresh_and_period(self):
        info = '周围发生中毒时，暂时提升攻击力。\n再次触发会刷新持续时间。'
        messages = ' '.join(m for _, m in cs.affix_info(info))
        self.assertEqual(levels(cs.affix_info(info)).count('FAIL'), 2)
        self.assertIn('刷新', messages)
        self.assertIn('句号', messages)

    def test_accepted_infos_pass(self):
        for info in ACCEPTED_INFOS:
            self.assertEqual(cs.affix_info(info), [], info)

    def test_percent_fails(self):
        self.assertIn('FAIL', levels(cs.affix_info('攻击力提升20%')))

    def test_arts_prefix(self):
        self.assertEqual(levels(cs.arts_caption('专用战技：贯穿毒手\n\n指尖向前用力刺出，贯穿敌人身体的战技。')), ['FAIL'])
        self.assertEqual(levels(cs.arts_caption('战技：王者十字\n跃至空中')), ['FAIL'])
        self.assertEqual(cs.arts_caption('突刺武器对付持盾敌人时的战技。蓄力之后，大幅度向前跨出使出浑身一刺。'), [])

    def test_arts_info_native_style(self):
        self.assertEqual(levels(cs.arts_info('指尖向前用力刺出，贯穿敌人身体，\n大量累积剧毒。')), ['WARN', 'WARN'])
        self.assertEqual(cs.arts_info('蓄力之后，大幅度向前跨出从正面突破防御'), [])

    def test_lint_changed_skips_unchanged_text(self):
        class Rep:
            def __init__(self):
                self.items = []

            def add(self, level, check, obj, message, **detail):
                self.items.append(level)
        rep = Rep()
        text = {'AttachEffectName': '周围中毒时强化攻击'}
        cs.lint_changed(rep, 'copy-style', 'x', text, dict(text), {'AttachEffectName': cs.affix_name})
        self.assertEqual(rep.items, [])
        cs.lint_changed(rep, 'copy-style', 'x', text, {}, {'AttachEffectName': cs.affix_name})
        self.assertEqual(rep.items, ['FAIL'])


if __name__ == '__main__':
    unittest.main()
