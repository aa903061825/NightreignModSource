"""hks_v9.py (黑月大剑平砍蓄力附魔):
data/hks-bm-enchant.json = HKS_HUNKS for c0000.hks FourHeroesWeaponsOnlyUpdate.
Maintains synced hand markers 89762416 (StateInfo 2413, right hand Black Moon active) and
89762424 (StateInfo 2414, left hand Black Moon active) so a137/a26 Type96 475851/475850 only light up
the active Black Moon Greatsword blade (10300 / 20300) before emitting sword waves, without affecting
other greatswords or a holstered Black Moon on the back.
Usage: py -3 scripts/hks_v9.py
"""
import json, sys
from pathlib import Path

sys.stdout.reconfigure(encoding='utf-8')
W = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(W / 'scripts'))
import rd  # noqa: E402

src, root = rd.head()
hks_path = rd.eff('action/script/c0000.hks', root)
norm = hks_path.read_text('utf-8').replace('\r\n', '\n')

BEFORE = '''    if radahnGravity ~= (env(GetSpEffectID, 1262658) == TRUE) then
        if radahnGravity then act(AddSpEffect, 1262658) else act(ClearSpEffect, 1262658) end
    end
end
'''
AFTER = '''    if radahnGravity ~= (env(GetSpEffectID, 1262658) == TRUE) then
        if radahnGravity then act(AddSpEffect, 1262658) else act(ClearSpEffect, 1262658) end
    end
    -- 黑月大剑发剑气前蓄力附魔（a137/a26 Type96 475851/475850 门控 StateInfo 2413 右手 / 2414 左手）
    if (NRFC_COM or env(IsCOMPlayer)) ~= TRUE then
        local bmRight = c_Style ~= HAND_LEFT_BOTH and (NRFC_WSP[HAND_RIGHT] or env(GetEquipWeaponSpecialCategoryNumber, HAND_RIGHT)) == 995
        local bmLeft = c_Style ~= HAND_RIGHT_BOTH and (NRFC_WSP[HAND_LEFT] or env(GetEquipWeaponSpecialCategoryNumber, HAND_LEFT)) == 995
        if bmRight ~= (env(GetSpEffectID, 89762416) == TRUE) then
            if bmRight then act(AddSpEffect, 89762416) else act(ClearSpEffect, 89762416) end
        end
        if bmLeft ~= (env(GetSpEffectID, 89762424) == TRUE) then
            if bmLeft then act(AddSpEffect, 89762424) else act(ClearSpEffect, 89762424) end
        end
    end
end
'''

assert norm.count(BEFORE) == 1, f'expected once ({norm.count(BEFORE)})'
i_fn = norm.index('function FourHeroesWeaponsOnlyUpdate()')
i_next = norm.index('function Modpage()')
assert i_fn < norm.index(BEFORE) < i_next, 'anchor is not inside FourHeroesWeaponsOnlyUpdate'
assert '89762416' not in norm and '89762424' not in norm

spec = {'hunks': [{'owner': 'FourHeroesWeaponsOnlyUpdate/bm-enchant-hand-markers', 'before': BEFORE, 'after': AFTER}]}
(W / 'data/hks-bm-enchant.json').write_text(json.dumps(spec, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
print(f'Wrote data/hks-bm-enchant.json (anchor unique in {hks_path})')
