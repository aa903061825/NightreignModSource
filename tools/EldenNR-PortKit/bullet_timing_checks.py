"""Check delayed periodic children against finite carrier lifetime.

Only Bullet rows reached by the requested object closure are inspected. A hit
child is independent of a periodic child; having HitBulletID does not make an
unreachable interval branch valid. Zero/negative lifetime and disabled periodic
generators are outside this finite positive-lifetime check.
"""
import math


def check(candidate, report, nodes):
    for param, row_id in sorted(nodes):
        if param != 'Bullet':
            continue
        row = candidate.get(param, row_id)
        if row is None:
            continue
        cells = row['cells']
        child = cells.get('intervalCreateBulletId', -1)
        life = cells.get('life', -1)
        jitter = cells.get('lifeRandomRange', 0)
        wait = cells.get('intervalCreateWaitTime', 0)
        interval_max = cells.get('intervalCreateTimeMax', 0)
        numbers = (life, jitter, wait, interval_max)
        if (not isinstance(child, int) or child <= 0
                or not all(isinstance(v, (int, float)) and math.isfinite(v) for v in numbers)
                or life <= 0 or wait <= 0 or interval_max <= 0 or jitter < 0):
            continue
        # PARAMDEF specifies a nonnegative additive random lifetime range.
        # Strictly earlier death is proven unreachable; equality is not failed
        # because the engine's same-frame ordering has not been established.
        if life + jitter < wait - 1e-6:
            report.add('FAIL', 'bullet-interval-lifetime',
                       f'Bullet:{row_id}.intervalCreateWaitTime',
                       f'载体最多存活 {life + jitter:g} 秒，但周期子弹 {child} 要等 {wait:g} 秒，延迟分支无法生成',
                       life=life, lifeRandomRange=jitter, wait=wait, child=child)
        elif life < wait - 1e-6:
            report.add('WARN', 'bullet-interval-lifetime',
                       f'Bullet:{row_id}.intervalCreateWaitTime',
                       f'载体基础寿命 {life:g} 秒小于等待 {wait:g} 秒，子弹 {child} 依赖随机寿命才能生成',
                       life=life, lifeRandomRange=jitter, wait=wait, child=child)
