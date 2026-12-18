"""weightUpdates on a real NA15 module (profile table, read-only; nothing is written).
    py -3.11 -B -X utf8 test_profile_weights.py --dll <NightreignIndependentAffinity.dll>"""
import argparse
from pathlib import Path
import pefile
from extend_affinity import profile_weights, PROFILE_TABLE_RVA, PROFILE_STRIDE

p = argparse.ArgumentParser()
p.add_argument('--dll', type=Path, required=True)
raw = p.parse_args().dll.read_bytes()
pe = pefile.PE(data=raw)
w = lambda prof, a, b, c: dict(profile=prof, affinity=a, before=b, after=c)
_, after, changes = profile_weights(pe, raw, [w(0, 1, 1, 3), w(0, 2, 1, 3), w(0, 13, 1, 3)])
blk = after[:PROFILE_STRIDE]
pairs = [(blk[3 + 2 * i], blk[4 + 2 * i]) for i in range(blk[2])]
assert blk[0] == 21 == sum(x for _, x in pairs), blk
assert {a: x for a, x in pairs if x != 1} == {1: 3, 2: 3, 13: 3}, pairs
assert after[PROFILE_STRIDE:] == pe.get_data(PROFILE_TABLE_RVA + PROFILE_STRIDE, len(after) - PROFILE_STRIDE), 'other profiles changed'
assert [c['affinity'] for c in changes] == [1, 2, 13]
rejected = 0
for bad in ([w(0, 1, 2, 3)],                    # stale preimage
            [w(4, 1, 1, 3)],                    # affinity not in the profile
            [w(0, 1, 1, 1)],                    # no change
            [w(0, 1, 1, 3), w(0, 1, 3, 4)],     # repeated
            [w(14, 1, 1, 3)],                   # profile outside the ABI
            [w(4, 6, 1, 0)],                    # empties the profile
            [w(0, 1, 1, 256)],                  # exceeds u8
            [dict(w(0, 1, 1, 3), extra=1)]):    # unknown field
    try:
        profile_weights(pe, raw, bad)
    except ValueError:
        rejected += 1
    else:
        raise AssertionError(('accepted', bad))
print('PASS profile weights; rejected', rejected)
