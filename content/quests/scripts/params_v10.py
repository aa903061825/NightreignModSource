"""params_v10.py (黑月大剑双持双波):
  data/params-v10.json = data/wave-rows.json +
    - Bullet 89762425 (黑月大剑 左手刀尖探针, clone of 9790000, same as 89762424)
    - Bullet 89762426 (黑月大剑 左手平砍光波, clone of 99646013, identical fields to 89762420 incl. B-grade FXR 99875852)
    - BehaviorParam_PC 900000764 (judge 9764 -> Bullet 89762425)
    - BehaviorParam_PC 900000765 (judge 9765 -> Bullet 89762426)
Usage: py -3 scripts/params_v10.py
"""
import copy, json, sys
from pathlib import Path

sys.stdout.reconfigure(encoding='utf-8')
W = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(W / 'scripts'))
import rd  # noqa: E402

BUL_PROBE_R, BUL_WAVE_R = 89762424, 89762420
BUL_PROBE_L, BUL_WAVE_L = 89762425, 89762426
BEH_PROBE_R, BEH_WAVE_R = 900000761, 900000762
BEH_PROBE_L, BEH_WAVE_L = 900000764, 900000765
JUDGE_PROBE_L, JUDGE_WAVE_L = 9764, 9765


def main():
    src, root = rd.head()
    reg = rd.eff('regulation.bin', root)
    pp = json.loads((W / 'data/wave-rows.json').read_text('utf-8-sig'))
    for r in pp['rows']:
        if 'donorRowId' in r: r['donor'] = str(reg)
    pp['regulation'] = str(reg)

    bul = rd.byid('Bullet', reg)
    beh = rd.byid('BehaviorParam_PC', reg)
    for rid in (BUL_PROBE_L, BUL_WAVE_L):
        assert rid not in bul, f'Bullet:{rid} already in head regulation'
    for rid in (BEH_PROBE_L, BEH_WAVE_L):
        assert rid not in beh, f'BehaviorParam_PC:{rid} already in head regulation'
    for suffix in (764, 765):
        assert not [r for r in beh if 900000000 <= r < 1000000000 and r % 1000 == suffix], suffix

    pp10 = copy.deepcopy(pp)
    find_row = lambda t, rid: copy.deepcopy(next(r for r in pp10['rows'] if r['table'] == t and r['rowId'] == rid))

    # 1. Left-hand probe Bullet 89762425 (mirror of 89762424)
    r_probe = find_row('Bullet', BUL_PROBE_R)
    r_probe['rowId'] = BUL_PROBE_L
    r_probe['afterName'] = '黑月大剑 左手刀尖探针（无判定）'
    pp10['rows'].append(r_probe)


    # 2. Left-hand wave Bullet 89762426 (mirror of 89762420, incl. B-grade FXR 99875852)
    r_wave = find_row('Bullet', BUL_WAVE_R)
    r_wave['rowId'] = BUL_WAVE_L
    r_wave['afterName'] = '黑月大剑 左手平砍光波（随左手挥砍方向）'
    pp10['rows'].append(r_wave)


    # 3. BehaviorParam_PC 900000764 / 900000765

    for src_beh, new_beh, judge, ref_bul, name in (
        (BEH_PROBE_R, BEH_PROBE_L, JUDGE_PROBE_L, BUL_PROBE_L, '黑月大剑 左手刀尖探针行为'),
        (BEH_WAVE_R, BEH_WAVE_L, JUDGE_WAVE_L, BUL_WAVE_L, '黑月大剑 左手平砍光波行为'),
    ):
        r_beh = find_row('BehaviorParam_PC', src_beh)
        r_beh['rowId'] = new_beh
        r_beh['afterName'] = name
        for f in r_beh['fields']:
            if f['field'] == 'behaviorJudgeId':
                f['after'] = judge % 1000
            elif f['field'] == 'refId':
                f['after'] = ref_bul
        pp10['rows'].append(r_beh)


    (W / 'data/params-v10.json').write_text(json.dumps(pp10, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print('Wrote data/params-v10.json',len(pp10['rows']))


if __name__ == '__main__':
    main()
