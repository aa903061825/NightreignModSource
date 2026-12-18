import unittest
from bullet_timing_checks import check


class Rows:
    def __init__(self, **cells):
        self.cells = dict(life=0.06, lifeRandomRange=0,
                          intervalCreateWaitTime=0.1, intervalCreateTimeMax=0.06,
                          intervalCreateBulletId=200, HitBulletID=300)
        self.cells.update(cells)

    def get(self, param, row_id):
        return {'cells': self.cells}


class Report:
    def __init__(self):
        self.items = []

    def add(self, level, *args, **kwargs):
        self.items.append(level)


class BulletTimingTests(unittest.TestCase):
    def result(self, **cells):
        report = Report()
        check(Rows(**cells), report, {('Bullet', 100)})
        return report.items

    def test_hit_branch_does_not_hide_unreachable_periodic_branch(self):
        self.assertEqual(self.result(), ['FAIL'])

    def test_restored_carrier_reaches_wait(self):
        self.assertEqual(self.result(life=0.25), [])

    def test_random_lifetime_can_only_partially_reach_wait(self):
        self.assertEqual(self.result(lifeRandomRange=0.1), ['WARN'])

    def test_disabled_and_infinite_carriers_are_excluded(self):
        for cells in [dict(life=-1), dict(life=0), dict(intervalCreateTimeMax=0),
                      dict(intervalCreateBulletId=-1), dict(intervalCreateWaitTime=0)]:
            with self.subTest(cells=cells):
                self.assertEqual(self.result(**cells), [])

    def test_same_frame_ordering_not_invented(self):
        self.assertEqual(self.result(life=0.1), [])

    def test_only_selected_bullet_rows_are_checked(self):
        report = Report()
        check(Rows(), report, {('Magic', 100)})
        self.assertEqual(report.items, [])


if __name__ == '__main__':
    unittest.main()
