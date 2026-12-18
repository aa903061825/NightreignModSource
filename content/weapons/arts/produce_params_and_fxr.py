"""Step 4A: Produce complete PARAM plan, FXR conversion, and parameters/regulation.bin."""
import base64
import collections
import copy
import json
import re
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit/weaponport"))
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit"))

import core, portkit as pk, port_gates as pg
import params as wp_params
import fxr as wp_fxr
import nr_default_zero
from state_type_collision import NR_NATIVE_STATES
from effect_bank import read_banks
from native_reuse import different_effects

WORK = Path(__file__).resolve().parent
S = WORK / 'source'
F = WORK / 'fxr'
F.mkdir(exist_ok=True)
PREFIX = 'NRErrArts11'
POOL = 18200000
EFF = {p.relative_to(WORK/'base').as_posix(): str(p) for p in (WORK/'base').rglob('*') if p.is_file()}
BASE_REG = Path(EFF['regulation.bin'])
DESIGN = core.load(WORK / 'design.json')
RES = core.load(WORK / 'ranges.json')

# Load Regulations
er_reg = pk.Regulation('er', core.ER / 'regulation.bin')
err_reg = pk.Regulation('er', core.ERR / 'regulation.bin')
nr_reg = pk.Regulation('nr', BASE_REG)

# Inspect NR Sacred Blade (201, a651) holy enchant donor first!
nr_reader = pg.AnimationReader(pk, [Path(EFF['chr/c0000.anibnd.dcx']).parent.parent], S / 'nr-reader')
a651 = nr_reader.tae(651)
sb_sps = sorted({ev['Parameters'][k] for a in a651.values() for ev in a.get('Events', [])
                 if ev['Type'] == 331 for k in ('SpEffectID_EnoughFP', 'SpEffectID')
                 if isinstance((ev.get('Parameters') or {}).get(k), int) and ev['Parameters'][k] > 0})
nr_reg.fetch({'SpEffectParam': sb_sps})
sb_cycs = []
for sp in sb_sps:
    r = nr_reg.get('SpEffectParam', sp)
    if r and r['cells'].get('cycleOccurrenceSpEffectId', -1) > 0:
        sb_cycs.append((sp, r['cells']['cycleOccurrenceSpEffectId']))
nr_reg.fetch({'SpEffectParam': [c for _, c in sb_cycs]})
print("=== NR SACRED BLADE ENCHANT DONORS ===")
sb_rh_trig, sb_rh_buf, sb_lh_trig, sb_lh_buf = None, None, None, None
for trig, buf in sb_cycs:
    tc = nr_reg.get('SpEffectParam', trig)['cells']
    bc = nr_reg.get('SpEffectParam', buf)['cells']
    print(f"  trig={trig}(cond={tc.get('invocationConditionsStateChange1')},spCat={tc.get('spCategory')}) -> buf={buf}(vfx={bc.get('vfxId')},icon={bc.get('iconId')},endur={bc.get('effectEndurance')},dark={bc.get('darkAttackPower')},wepChg={bc.get('wepParamChange')},hand={bc.get('playerHandValue')},netSync={bc.get('isDisableNetSync')})")
    if bc.get('wepParamChange', 0) == 2:
        sb_lh_trig, sb_lh_buf = trig, buf
    elif bc.get('darkAttackPower', 0) > 0 or bc.get('vfxId', -1) > 0:
        sb_rh_trig, sb_rh_buf = trig, buf
assert sb_rh_buf and sb_lh_buf, f"Could not find Sacred Blade RH/LH enchant donors from {sb_cycs}"

# Check NR Sacred Blade SpEffectVfxParam
sb_vfx_rh = nr_reg.get('SpEffectParam', sb_rh_buf)['cells']['vfxId']
sb_vfx_lh = nr_reg.get('SpEffectParam', sb_lh_buf)['cells']['vfxId']
print(f"  Using NR native Sacred Blade holy enchant VFX: RH={sb_vfx_rh}, LH={sb_vfx_lh}")

# Allocators inside reserved private blocks
cursors = {}
limits = {}
for t in ('Bullet', 'AtkParam_Pc', 'SpEffectParam', 'SpEffectVfxParam', 'AttackElementCorrectParam'):
    r = RES['private-' + t]
    cursors[t] = int(r['start'])
    limits[t] = int(r['end'])

def alloc(table):
    v = cursors[table]
    assert v <= limits[table], f"Exhausted reserved pool for {table}: {v} > {limits[table]}"
    cursors[table] = v + 1
    return v

# Load cached tables
er_beh = {r['id']: r['cells'] for r in core.rows(WORK / 'query/er-BehaviorParam_PC.json')}
err_beh = {r['id']: r['cells'] for r in core.rows(WORK / 'query/err-BehaviorParam_PC.json')}
er_bul = {r['id']: r['cells'] for r in core.rows(WORK / 'query/er-Bullet.json')}
er_atk = {r['id']: r['cells'] for r in core.rows(WORK / 'query/er-AtkParam_Pc.json')}
err_atk = {r['id']: r['cells'] for r in core.rows(WORK / 'query/err-AtkParam_Pc.json')}
nr_atk = {r['id']: r['cells'] for r in core.rows(WORK / 'query/nr-AtkParam_Pc.json')}
nr_sa = {r['id']: r['cells'] for r in core.rows(WORK / 'query/nr-SwordArtsParam.json')}
nr_wep = {r['id']: r['cells'] for r in core.rows(WORK / 'query/nr-EquipParamWeapon.json')}
nr_cw = {r['id']: r['cells'] for r in core.rows(WORK / 'query/nr-EquipParamCustomWeapon.json')}
nr_beh = {r['id']: r['cells'] for r in core.rows(WORK / 'query/nr-BehaviorParam_PC.json')}

# Also query full ERR Bullet & NR Bullet so we have complete cells
err_bul_q = WORK / 'query/err-Bullet.json'
if not err_bul_q.exists():
    subprocess.run([str(core.INSPECT), 'er', str(core.ERR / 'regulation.bin'), str(core.PARAMDEX / 'ER/Defs'),
                    'Bullet', '*', str(err_bul_q)], check=True)
err_bul = {r['id']: r['cells'] for r in core.rows(err_bul_q)}
nr_bul_q = WORK / 'query/nr-Bullet.json'
if not nr_bul_q.exists():
    subprocess.run([str(core.INSPECT), 'nr', str(BASE_REG), str(core.PARAMDEX / 'NR/Defs'),
                    'Bullet', '*', str(nr_bul_q)], check=True)
nr_bul = {r['id']: r['cells'] for r in core.rows(nr_bul_q)}

# Index source BehaviorParam_PC by (fam, loc, var)
def idx_beh(tbl):
    m = {}
    for rid, c in tbl.items():
        m[(rid // 100000000, rid % 1000, c.get('variationId', 0))] = (rid, c)
    return m
er_beh_idx = idx_beh(er_beh)
err_beh_idx = idx_beh(err_beh)


DROP_SP = {1663, 4750000, 4750200, 4750300, 4601080, 5005000, 100330, 150910, 150500, 150514, 4000000, 4000010}

# Fetch needed SpEffects & AttackElementCorrectParam from ER / ERR / NR
SHRIEK_SP_IDS = [20000900, 20000901, 20000910, 20000911, 20000920, 20000921, 20000922, 20000923, 20000925, 20000926, 20000927, 20000928]
er_reg.fetch({'SpEffectParam': SHRIEK_SP_IDS, 'AttackElementCorrectParam': [51010, 51030, 51080]})
err_reg.fetch({'SpEffectParam': [970, 971, 972, 973, 5011011, 5011012, 5011013], 'AttackElementCorrectParam': [51130, 1202000500]})
nr_reg.fetch({'SpEffectParam': SHRIEK_SP_IDS + [18620017, 513030, 513031, 1730], 'AttackElementCorrectParam': [51010, 51030, 51080, 51180]})

# Output accumulators
rows_out = []
defs_out = []
native_selected = collections.defaultdict(dict)
idmap_params = collections.defaultdict(dict)

def record_native_donor(table, did, cells):
    native_selected[table][str(did)] = {'cells': cells}

def diff_fields(donor_cells, new_cells):
    fs = []
    for k, v in new_cells.items():
        if k in donor_cells and donor_cells[k] != v:
            fs.append({'field': k, 'before': donor_cells[k], 'after': v})
    return fs

def add_row(table, rid, donor_id, donor_cells, new_cells, name, reserve_def=True):
    record_native_donor(table, donor_id, donor_cells)
    rows_out.append({
        'table': table, 'rowId': rid, 'operation': 'added',
        'donor': str(BASE_REG), 'donorRowId': donor_id, 'afterName': name,
        'fields': diff_fields(donor_cells, new_cells),
    })
    if reserve_def:
        defs_out.append({
            'type': table, 'id': rid, 'physicalPath': 'regulation.bin',
            'definitionOwner': f'PARAM:{table}:{rid}', 'semanticName': name,
            'consumers': [f'{PREFIX} closure'], 'remappable': False,
        })

# ------------------------------------------------------------------------------
# 1. Private AttackElementCorrectParam (51130 -> Faith, 1202000500 -> STR25/DEX25/FTH50)
# ------------------------------------------------------------------------------
aec_map = {}
aec_donor_cells = nr_reg.get('AttackElementCorrectParam', 51010)['cells']
for src_aec, label in [(51130, 'Dragonbolt Faith AEC'), (1202000500, 'Miquella Sacred Light AEC')]:
    tid = alloc('AttackElementCorrectParam')
    aec_map[src_aec] = tid
    idmap_params['AttackElementCorrectParam'][str(src_aec)] = tid
    src_c = err_reg.get('AttackElementCorrectParam', src_aec)['cells']
    c = copy.deepcopy(aec_donor_cells)
    for k, v in src_c.items():
        if k in c:
            c[k] = v
    add_row('AttackElementCorrectParam', tid, 51010, aec_donor_cells, c, f'{PREFIX} {label}')
print(f"Allocated AttackElementCorrectParam: {aec_map}")

# ------------------------------------------------------------------------------
# 2. Private SpEffectParam:
#    - 803 Beast's Step buff (5011013 -> private direct 6s +12% Bestial Incantations, subCat=23, icon=20207)
#    - 1059 Miquella's Sacred Light holy enchant (970->971 RH, 972->973 LH, cloned from NR Sacred Blade)
#    - 4190 Shriek of Sorrow 12-row low-HP phys boost (20000900..20000928, cloned from NR with ER vanilla dmg rates)
# ------------------------------------------------------------------------------
sp_map = {}

# 2A. 803 Beast's Step buff (mapped from ERR 5011013)
sp_beast_id = alloc('SpEffectParam')
sp_map[5011013] = sp_beast_id
idmap_params['SpEffectParam']['5011013'] = sp_beast_id
donor_beast = nr_reg.get('SpEffectParam', 18620017)['cells']
c = copy.deepcopy(donor_beast)
c['iconId'] = 20207
c['effectEndurance'] = 6.0
c['spCategory'] = 20
c['stateInfo'] = 0
c['magicSubCategoryChange1'] = 23
c['physicsAttackRate'] = 1.12
c['magicAttackRate'] = 1.12
c['fireAttackRate'] = 1.12
c['thunderAttackRate'] = 1.12
c['darkAttackRate'] = 1.12
c['isDisableNetSync'] = 0
add_row('SpEffectParam', sp_beast_id, 18620017, donor_beast, c, f'{PREFIX} Beast Step Bestial Buff')

# 2B. 1059 Miquella's Sacred Light holy weapon enchant (970->971 RH, 972->973 LH)
sp_971_id = alloc('SpEffectParam')
sp_973_id = alloc('SpEffectParam')
sp_970_id = alloc('SpEffectParam')
sp_972_id = alloc('SpEffectParam')
for src_sp, dst_sp in [(970, sp_970_id), (971, sp_971_id), (972, sp_972_id), (973, sp_973_id)]:
    sp_map[src_sp] = dst_sp
    idmap_params['SpEffectParam'][str(src_sp)] = dst_sp

sb_rh_dark = nr_reg.get('SpEffectParam', sb_rh_buf)['cells'].get('darkAttackPower', 30)
print(f"  NR Sacred Blade darkAttackPower = {sb_rh_dark}; setting Miquella Sacred Light darkAttackPower = {max(30, sb_rh_dark)}")

for src_trig, dst_trig, donor_trig, dst_buf, label in [
    (970, sp_970_id, sb_rh_trig, sp_971_id, 'Miquella Enchant Trigger RH'),
    (972, sp_972_id, sb_lh_trig, sp_973_id, 'Miquella Enchant Trigger LH'),
]:
    dc = nr_reg.get('SpEffectParam', donor_trig)['cells']
    c = copy.deepcopy(dc)
    c['cycleOccurrenceSpEffectId'] = dst_buf
    c['isDisableNetSync'] = 0
    add_row('SpEffectParam', dst_trig, donor_trig, dc, c, f'{PREFIX} {label}')

for src_buf, dst_buf, donor_buf, cyc_anti_undead, vfx_id, label in [
    (971, sp_971_id, sb_rh_buf, 513030, sb_vfx_rh, 'Miquella Holy Enchant RH'),
    (973, sp_973_id, sb_lh_buf, 513031, sb_vfx_lh, 'Miquella Holy Enchant LH'),
]:
    dc = nr_reg.get('SpEffectParam', donor_buf)['cells']
    c = copy.deepcopy(dc)
    c['effectEndurance'] = 15.0
    c['motionInterval'] = 0.06
    c['cycleOccurrenceSpEffectId'] = cyc_anti_undead
    c['darkAttackPowerRate'] = 1.04
    c['darkAttackPower'] = max(30, sb_rh_dark)
    c['weakDmgRateB'] = 1.05
    c['vfxId'] = vfx_id
    c['iconId'] = 20066
    c['isDisableNetSync'] = 0
    add_row('SpEffectParam', dst_buf, donor_buf, dc, c, f'{PREFIX} {label}')

# 2C. 4190 Shriek of Sorrow 12-row ER vanilla 4-tier low-HP physical damage boost
shriek_map = {}
for src_sp in SHRIEK_SP_IDS:
    tid = alloc('SpEffectParam')
    shriek_map[src_sp] = tid
    sp_map[src_sp] = tid
    idmap_params['SpEffectParam'][str(src_sp)] = tid

for src_sp in SHRIEK_SP_IDS:
    tid = shriek_map[src_sp]
    dc = nr_reg.get('SpEffectParam', src_sp)['cells']
    ec = er_reg.get('SpEffectParam', src_sp)['cells']
    c = copy.deepcopy(dc)
    # Restore ER vanilla damage boost fields & duration & internal chain pointers!
    for k in ('physicsAttackPowerRate', 'physicsAttackRate', 'atkPlayerDmgCorrectRate_Physics',
              'atkEnemyDmgCorrectRate_Physics', 'effectEndurance', 'motionInterval',
              'conditionalHpRate', 'hpRateCondition', 'triggerHpRate', 'invocationConditionsStateChange1',
              'invocationConditionsStateChange2', 'invocationConditionsStateChange3'):
        if k in ec and k in c:
            c[k] = ec[k]
    # Also copy any ER rate/damage field that differs from neutral 1.0/0.0 in ER!
    for k, v in ec.items():
        if k in c and any(tok in k.lower() for tok in ('attack', 'dmg', 'correct', 'hp')) and v not in (0, 1, 1.0, -1, None):
            if k not in ('changeHpPoint', 'changeHpRate'):
                c[k] = v
    # Remap internal Shriek chain pointers!
    for ptr in ('cycleOccurrenceSpEffectId', 'replaceSpEffectId'):
        if c.get(ptr) in shriek_map:
            c[ptr] = shriek_map[c[ptr]]
    if src_sp >= 20000920:
        c['iconId'] = 20406  # verified native NR attack-up icon
        c['vfxId'] = 8660    # verified native NR Shriek VFX
    c['isDisableNetSync'] = 0
    # Ensure no zero global rates (MARKER_SAFETY_GATE_FAILED)
    for k in ('hpRecoverRate', 'soulRate', 'fallDamageRate', 'lifeReductionRate'):
        if c.get(k) == 0:
            c[k] = 1
    for k in nr_default_zero.FIELDS:
        if c.get(k) == 0:
            c[k] = 1
    add_row('SpEffectParam', tid, src_sp, dc, c, f'{PREFIX} Shriek SpEff {src_sp}')

print(f"Allocated SpEffectParam ({len(sp_map)}): beast={sp_beast_id}, miquella={sp_970_id}..{sp_973_id}, shriek={shriek_map[20000900]}..{shriek_map[20000928]}")

# ------------------------------------------------------------------------------
# 3. Walk ALL Behavior -> Bullet / AtkParam_Pc closures for all 11 arts!
# ------------------------------------------------------------------------------
# Map source key (authority, table, source_id) -> target_id so ER and ERR never collide!
atk_map = {}   # (auth, src_atk_id) -> tid
bul_map = {}   # (auth, src_bul_id) -> tid
beh_specs = [] # list of (target_beh_id, auth, src_beh_id, target_var, target_loc, art_name)

# Collect all Behavior roots
needed_buls = collections.OrderedDict() # (auth, bid) -> True
needed_atks = collections.OrderedDict() # (auth, aid) -> True

def queue_bullet(auth, bid):
    if bid <= 0 or (auth, bid) in needed_buls:
        return
    tbl = er_bul if auth == 'er' else err_bul
    if bid not in tbl:
        raise SystemExit(f"Missing {auth} Bullet {bid}")
    needed_buls[(auth, bid)] = True
    bc = tbl[bid]
    if bc.get('atkId_Bullet', -1) > 0:
        needed_atks[(auth, bc['atkId_Bullet'])] = True
    for nxt_k in ('HitBulletID', 'intervalCreateBulletId'):
        nxt = bc.get(nxt_k, -1)
        if isinstance(nxt, int) and nxt > 0:
            queue_bullet(auth, nxt)

# Perfume variation mapping: NR variation -> ER variation
PERF_VAR_MAP = {0: 6000, 17900: 6000, 17901: 6001, 17902: 6002, 17903: 6003}

for art in DESIGN:
    auth = art['authority']
    bidx = er_beh_idx if auth == 'er' else err_beh_idx
    vars_list = [(v, PERF_VAR_MAP[v]) for v in (0, 17900, 17901, 17902, 17903)] if art['isPerfume'] else [(0, 0)]
    for src_j_str, new_j in sorted(art['judgeMap'].items(), key=lambda kv: int(kv[0])):
        src_j = int(src_j_str)
        sfam, sloc = src_j // 1000, src_j % 1000
        tfam, tloc = new_j // 1000, new_j % 1000
        for tvar, svar in vars_list:
            hit = bidx.get((sfam, sloc, svar))
            assert hit is not None, f"Missing {auth} Behavior ({sfam},{sloc},v={svar}) for {art['name']}"
            srid, bc = hit
            trid = tfam * 100000000 + tvar * 1000 + tloc
            beh_specs.append((trid, auth, srid, bc, tvar, tloc, art['name']))
            rt, ref = bc.get('refType'), bc.get('refId', -1)
            if rt == 0 and ref > 0:
                needed_atks[(auth, ref)] = True
            elif rt == 1 and ref > 0:
                queue_bullet(auth, ref)

print(f"\nClosure resolved: {len(beh_specs)} BehaviorParam_PC, {len(needed_buls)} Bullet, {len(needed_atks)} AtkParam_Pc")

# Pre-allocate IDs for all Bullets & AtkParam_Pc
for key in needed_atks:
    tid = alloc('AtkParam_Pc')
    atk_map[key] = tid
    idmap_params['AtkParam_Pc'][f"{key[0]}:{key[1]}"] = tid
for key in needed_buls:
    tid = alloc('Bullet')
    bul_map[key] = tid
    idmap_params['Bullet'][f"{key[0]}:{key[1]}"] = tid

# Rule 3A measured ratios for ERR-only AtkParam_Pc flat damage & stamina
ERR_ATK_SCALE = {
    'atkPhys': 0.488, 'atkMag': 0.520, 'atkFire': 0.484,
    'atkThun': 0.426, 'atkDark': 0.394, 'atkStam': 0.100,
    'atkSuperArmor': 1.000,
}

# Build AtkParam_Pc rows
ATK_FALLBACK_DONOR = 300000010
SUBCAT = [f'subCategory{i}' for i in range(1, 5)] + [f'magicSubCategoryChange{i}' for i in range(1, 4)]

for (auth, sid), tid in atk_map.items():
    sc = (er_atk if auth == 'er' else err_atk)[sid]
    did = sid if sid in nr_atk else ATK_FALLBACK_DONOR
    dc = nr_atk[did]
    c = copy.deepcopy(dc)
    for k, v in sc.items():
        if k in c:
            c[k] = v
    # Scale ERR-only flat values by 3A measured ratios
    if auth == 'err':
        for f, ratio in ERR_ATK_SCALE.items():
            if f in c and isinstance(c[f], (int, float)) and c[f] > 0:
                c[f] = max(1, round(c[f] * ratio))
    # Remap AttackElementCorrectParam
    aec = c.get('overwriteAttackElementCorrectId', -1)
    if aec in aec_map:
        c['overwriteAttackElementCorrectId'] = aec_map[aec]
    # Remap / clean spEffectId0..4
    for j in range(5):
        fk = f'spEffectId{j}'
        v = c.get(fk, -1)
        if v in DROP_SP:
            c[fk] = -1
        elif v in sp_map:
            c[fk] = sp_map[v]
    # ER_TAG_REMAP on attack subcategories
    for k in ('subCategory1', 'subCategory2', 'subCategory3', 'subCategory4'):
        if sc.get(k) in wp_params.ER_TAG_REMAP and c.get(k) == sc.get(k):
            c[k] = wp_params.ER_TAG_REMAP[c[k]]
    # Deduplicate tags
    seen_t = set()
    for k in ('subCategory1', 'subCategory2', 'subCategory3', 'subCategory4'):
        v = c.get(k, 0)
        if v:
            if v in seen_t: c[k] = 0
            else: seen_t.add(v)

    if 'unknown_5d' in c:
        c['unknown_5d'] = 1

    mv = c.get('atkPhysCorrection') or max((c.get(k) or 0) for k in nr_default_zero.SCALED)
    ult = mv if mv > 0 else round(0.83 * sum((c.get(k) or 0) for k in nr_default_zero.DAMAGE))
    if ult > 0:
        for k in nr_default_zero.ATK_FIELDS:
            if k in c and (c.get(k) == 0 or did == ATK_FALLBACK_DONOR):
                c[k] = ult
    add_row('AtkParam_Pc', tid, did, dc, c, f'{PREFIX} Atk {auth}:{sid}')

# Build Bullet rows
BUL_FALLBACK_DONOR = 10000000
for (auth, sid), tid in bul_map.items():
    sc = (er_bul if auth == 'er' else err_bul)[sid]
    did = sid if sid in nr_bul else BUL_FALLBACK_DONOR
    dc = nr_bul[did]
    c = copy.deepcopy(dc)
    for k, v in sc.items():
        if k in c:
            c[k] = v
    # Propagate ER DLC mayRemoteDetonate (+0x98 bit 2) into NR Bullet.xml pad_old bit 0!
    if sc.get('mayRemoteDetonate') and 'pad_old' in c:
        c['pad_old'] = int(c.get('pad_old') or 0) | 1
    # Mandatory NR_BULLET_DAMP_BYTES!
    for k, v in wp_params.NR_BULLET_DAMP_BYTES.items():
        if k in c:
            c[k] = v
    # ER u8 -1 -> NR 255
    if c.get('createLimitGroupId') == -1:
        c['createLimitGroupId'] = 255
    # Remap Atk / HitBullet / intervalCreateBullet
    if c.get('atkId_Bullet', -1) > 0 and (auth, c['atkId_Bullet']) in atk_map:
        c['atkId_Bullet'] = atk_map[(auth, c['atkId_Bullet'])]
    for nxt_k in ('HitBulletID', 'intervalCreateBulletId'):
        if c.get(nxt_k, -1) > 0 and (auth, c[nxt_k]) in bul_map:
            c[nxt_k] = bul_map[(auth, c[nxt_k])]
    # Remap / clean SpEffects
    for fk in ('spEffectIDForShooter', 'spEffectId0', 'spEffectId1', 'spEffectId2', 'spEffectId3', 'spEffectId4'):
        v = c.get(fk, -1)
        if v in DROP_SP:
            c[fk] = 0 if fk == 'spEffectIDForShooter' else -1
        elif v in sp_map:
            c[fk] = sp_map[v]
    add_row('Bullet', tid, did, dc, c, f'{PREFIX} Bul {auth}:{sid}')

# Build BehaviorParam_PC rows
BEH_FALLBACK_DONOR = 300000010
for trid, auth, srid, sc, tvar, tloc, aname in beh_specs:
    did = srid if srid in nr_beh else BEH_FALLBACK_DONOR
    dc = nr_beh[did]
    c = copy.deepcopy(dc)
    for k, v in sc.items():
        if k in c:
            c[k] = v
    c['variationId'] = tvar
    c['behaviorJudgeId'] = tloc
    rt, ref = c.get('refType'), c.get('refId', -1)
    if rt == 0 and (auth, ref) in atk_map:
        c['refId'] = atk_map[(auth, ref)]
    elif rt == 1 and (auth, ref) in bul_map:
        c['refId'] = bul_map[(auth, ref)]
    # Scale ERR-only stamina by /10
    if auth == 'err' and c.get('stamina', 0) > 0:
        c['stamina'] = max(1, round(c['stamina'] / 10))
    add_row('BehaviorParam_PC', trid, did, dc, c, f'{PREFIX} Beh {aname} v{tvar} j{tloc}')

# ------------------------------------------------------------------------------
# 4. Build 11 SwordArtsParam rows (18200001..18200011)
# ------------------------------------------------------------------------------
SA_DONORS = {
    510: 502, 803: 800, 1059: 201, 1164: 300,
    4040: 17900004, 4050: 17900004, 4060: 4070, 4130: 5130,
    4180: 218, 4190: 651, 4220: 1048,
}
for art in DESIGN:
    sid, tid = art['sourceArt'], art['targetArt']
    did = SA_DONORS[sid]
    dc = nr_sa[did]
    c = copy.deepcopy(dc)
    c['swordArtsType'] = art['targetType']
    c['textId'] = tid
    c['usePoint_L1'] = -1
    c['usePoint_L2'] = -1
    c['usePoint_R1'] = -1
    c['usePoint_R2'] = -1
    c['useMagicPoint_L1'] = art['fp']['L1']
    c['useMagicPoint_L2'] = art['fp']['L2']
    c['useMagicPoint_R1'] = art['fp']['R1']
    c['useMagicPoint_R2'] = art['fp']['R2']
    is_shield = (sid == 1164)
    c['isRefRightArts'] = 0 if is_shield else 1
    c['isGrayoutLeftHand'] = 0 if is_shield else 1
    c['isGrayoutRightHand'] = 0
    c['isGrayoutBothHand'] = 0
    c['iconId'] = art['iconId']
    c['sortGroupId'] = art['sortGroupId']
    c['sortId'] = art['sortId']
    c['usabilityTextId'] = art['usabilityTextId']
    c['defaultWepAttr'] = art['defaultWepAttr']
    c['enableSparringGrounds'] = 1
    c['sparringGroundsWeaponId'] = art['sparringWeaponId']
    # Set atkParamId to first valid private AtkParam_Pc of this art (for UI/reference)
    idmap_params['SwordArtsParam'][str(sid)] = tid
    add_row('SwordArtsParam', tid, did, dc, c, f"{PREFIX} {art['name']}")

# ------------------------------------------------------------------------------
# 5. Bound weapons, Perfume Bottle pools, and Active Shared Drop Pools!
# ------------------------------------------------------------------------------
# 5A. 4 private singleton SwordArtsTableParam rows (18200002, 18200003, 18200004, 18200011)
sat_rows_all = list(core.rows(WORK / 'query/nr-SwordArtsTableParam.json'))
sat_by_id = collections.defaultdict(list)
for r in sat_rows_all:
    sat_by_id[r['id']].append(r['cells'])
sat_donor_cells = sat_by_id[101][0]

for art in DESIGN:
    if isinstance(art['boundWeapon'], int):
        tid = art['targetArt']
        c = copy.deepcopy(sat_donor_cells)
        c['swordArtsId'] = tid
        c['chanceWeight'] = 100
        add_row('SwordArtsTableParam', tid, 101, sat_donor_cells, c, f"{PREFIX} {art['name']} bound table")

# 5B. Modified rows (EquipParamWeapon, EquipParamCustomWeapon, Perfume SAT 61500000..61530000)
modified_rows = []

# Update bound weapons' default swordArtsParamId on ALL variants (+0..+1800)
BOUND_WEP_DEFAULT = {
    1110000:  POOL + 2,  # 五指剑 -> 野兽步法
    2200000:  POOL + 3,  # 米凯拉骑士剑 -> 米凯拉的圣光
    32040000: POOL + 4,  # 龙爪盾 -> 龙雷
    24050000: POOL + 11, # 灵火火把 -> 唤起灵火
    61500000: POOL + 5,  # 火焰调香瓶 -> 四面火花香
    61510000: POOL + 6,  # 寒气调香瓶 -> 串联火花香
    61520000: POOL + 5,  # 癫火调香瓶 -> 四面火花香
    61530000: POOL + 6,  # 雷电调香瓶 -> 串联火花香
}
for base_wid, new_art in BOUND_WEP_DEFAULT.items():
    for wid, wc in sorted(nr_wep.items()):
        if base_wid <= wid < base_wid + 10000:
            old_art = wc.get('swordArtsParamId')
            if old_art != new_art:
                modified_rows.append({
                    'table': 'EquipParamWeapon', 'rowId': wid, 'occurrence': 0, 'operation': 'modified',
                    'fields': [{'field': 'swordArtsParamId', 'before': old_art, 'after': new_art}],
                })

# Update carriers of the 4 signature weapons -> their private singleton SwordArtsTableParam
BOUND_CARRIER_SAT = {
    1110000:  POOL + 2,
    2200000:  POOL + 3,
    32040000: POOL + 4,
    24050000: POOL + 11,
}
for cid, cc in sorted(nr_cw.items()):
    tw = cc.get('targetWeaponId')
    if tw in BOUND_CARRIER_SAT:
        new_sat = BOUND_CARRIER_SAT[tw]
        old_sat = cc.get('swordArtsTableId')
        if old_sat != new_sat:
            modified_rows.append({
                'table': 'EquipParamCustomWeapon', 'rowId': cid, 'occurrence': 0, 'operation': 'modified',
                'fields': [{'field': 'swordArtsTableId', 'before': old_sat, 'after': new_sat}],
            })

# Update 4 Perfume Bottles' private SAT 61500000..61530000:
#   occurrence 0: 503 -> 18200005 (四面火花香, weight 100)
#   cloneMatching: add 18200006 (串联火花香, weight 100)
clone_rows = []
for pid in (61500000, 61510000, 61520000, 61530000):
    old_sa = sat_by_id[pid][0]['swordArtsId']
    assert old_sa == 503, f"Expected SAT {pid} art 503, got {old_sa}"
    modified_rows.append({
        'table': 'SwordArtsTableParam', 'rowId': pid, 'occurrence': 0, 'operation': 'modified',
        'fields': [{'field': 'swordArtsId', 'before': 503, 'after': POOL + 5}],
    })
    clone_rows.append({
        'table': 'SwordArtsTableParam', 'rowId': pid, 'operation': 'cloneMatching',
        'sourceRowId': pid, 'sourceSelector': {'swordArtsId': 503},
        'selector': {'swordArtsId': POOL + 6},
        'afterName': f'{PREFIX} Perfume {pid} Rolling Sparks',
        'fields': [{'field': 'swordArtsId', 'after': POOL + 6}],
    })

# Append general Ashes of War to active shared random drop pools (197365xxxx + 197610xxxx + Beast Claw 968500000)
for art in DESIGN:
    sib = art.get('dropPoolSibling')
    if not sib:
        continue
    tid = art['targetArt']
    added_cnt = 0
    for sat_id, entries in sorted(sat_by_id.items()):
        if len(entries) < 3:
            continue
        is_active = (1973650000 <= sat_id < 1973660000) or (1976100000 <= sat_id < 1976200000) or (sib == 4070 and sat_id == 968500000)
        if not is_active:
            continue
        if any(e['swordArtsId'] == sib for e in entries) and not any(e['swordArtsId'] == tid for e in entries):
            clone_rows.append({
                'table': 'SwordArtsTableParam', 'rowId': sat_id, 'operation': 'cloneMatching',
                'sourceRowId': sat_id, 'sourceSelector': {'swordArtsId': sib},
                'selector': {'swordArtsId': tid},
                'afterName': f"{PREFIX} {art['name']} in SAT {sat_id}",
                'fields': [{'field': 'swordArtsId', 'after': tid}],
            })
            added_cnt += 1
    print(f"  Drop pool inject {art['name']} (sibling {sib}): +{added_cnt} active SAT pools")

print(f"\nTotal PARAM rows planned: added={len(rows_out)}, modified={len(modified_rows)}, cloneMatching={len(clone_rows)}")

# ------------------------------------------------------------------------------
# 6. FXR Inventory, Native-Reuse Check & Conversion via weaponport/fxr.mjs!
# ------------------------------------------------------------------------------
# Build fxr/lookup.json (NR + ERR common binders)
look = {'nr': {}, 'err': {}}
banks = [('nr', Path(EFF[rel])) for rel in ('sfx/sfxbnd_commoneffects.ffxbnd.dcx',
                                            'sfx/sfxbnd_commoneffects_dlc01.ffxbnd.dcx',
                                            'sfx/sfxbnd_c0000.ffxbnd.dcx') if EFF.get(rel)]
banks += [('err', p) for p in sorted((core.ERR / 'sfx').glob('*common*ffxbnd.dcx'))]
for side, path in banks:
    rep_p = F / f'{side}-{path.name}-members.json'
    if not rep_p.exists():
        subprocess.run([str(core.BINDER), 'memberlist', str(path), str(rep_p), 'shortname'], check=True)
    for m in core.load(rep_p)['Members']:
        look[side].setdefault(m['Name'].lower(), dict(binder=str(path), member=m))
core.save(F / 'lookup.json', look)

# Gather ALL FXR roots from:
#   (a) Our 11 TAEs (Types 96 & 118, excluding -1 and skipping 1164 <40000 and 803 >=40100)
#   (b) All our added Bullet rows (sfxId_Bullet / sfxId_Hit / sfxId_Flick)
reader = pg.AnimationReader(pk, [core.ERR], S / 'reader', 'er')
fxr_roots = set()
tae_sounds = set()
for art in DESIGN:
    ta = reader.tae(art['sourceGroup']) or {}
    for aid in art['actions']:
        a = ta[aid]
        for ev in a.get('Events', []):
            t = ev['Type']
            p = ev.get('Parameters') or {}
            if t in (96, 118):
                fid = p.get('FFXID', -1)
                if isinstance(fid, int) and fid > 0:
                    fxr_roots.add(fid)
            elif t in (128, 129, 130, 131):
                st, snd = p.get('SoundType', -1), p.get('SoundID', -1)
                if isinstance(snd, int) and snd > 0:
                    tae_sounds.add((st, snd))

for r in rows_out:
    if r['table'] == 'Bullet':
        dc = native_selected['Bullet'][str(r['donorRowId'])]['cells']
        over = {f['field']: f['after'] for f in r['fields']}
        for k in ('sfxId_Bullet', 'sfxId_Hit', 'sfxId_Flick'):
            v = over.get(k, dc.get(k, -1))
            if isinstance(v, int) and v > 0:
                fxr_roots.add(v)

print(f"\n=== FXR ROOTS ({len(fxr_roots)} unique) ===")
# Check which FXRs exist in NR in NR format (nrHeader == 1) and don't represent a different effect!
nr_present = {fid for fid in fxr_roots if f'f{fid:09d}.fxr' in look['nr']}
# Read NR bank headers for nr_present
layers = [WORK / 'base']
rb_cache_p = F / 'native-reuse/effect-readback.json'
if rb_cache_p.exists():
    readback = core.load(rb_cache_p)
else:
    readback, _ = read_banks(pk, list(reversed(layers)), nr_present, F / 'native-reuse')
native_ok = {fid for fid in nr_present if (readback['effects'].get(str(fid)) or {}).get('nrHeader') == 1}
# Also check different_effects against ERR & ER!
diff_err = different_effects(pk, err_reg, readback['effects'], native_ok, F / 'native-reuse')
diff_er = different_effects(pk, er_reg, readback['effects'], native_ok, F / 'native-reuse')
native_reused = (native_ok - diff_err - diff_er) | {fid for fid in fxr_roots if fid < 10000 and fid in nr_present}
# Always treat < 10000 absent from NR (like 400 if absent) carefully: check where 400 lives!
print(f"  NR present: {len(nr_present)} | nrHeader==1: {len(native_ok)} | diff_err={sorted(diff_err)} | diff_er={sorted(diff_er)}")
print(f"  Native reused ({len(native_reused)}): {sorted(native_reused)[:20]}...")
to_port = sorted(fxr_roots - native_reused)
print(f"  Need porting ({len(to_port)}): {to_port}")
core.save(F / 'native-reused.json', sorted(native_reused))

# Check if any to_port < 10000 (like 400): inspect whether 400 is in ERR or ER or NR!
for fid in list(to_port):
    nm = f'f{fid:09d}.fxr'
    print(f"    to_port {fid}: in_err={nm in look['err']} in_nr={nm in look['nr']}")

# Close FXR -> FXR references (type 2001) via weaponport/fxr.mjs analyze
port_roots = set(to_port)
while True:
    selected, missing_fxr = [], []
    for fid in sorted(port_roots):
        if fid < 10000:
            continue
        nm = f'f{fid:09d}.fxr'
        r_fx = look['err'].get(nm) or look['nr'].get(nm)
        if not r_fx:
            missing_fxr.append(fid)
            continue
        resnm = nm.replace('.fxr', '.ffxreslist')
        rr = look['err'].get(resnm) or look['nr'].get(resnm)
        assert rr is not None, f'Missing reslist {resnm}'
        dst = F / 'source' / str(fid)
        dst.mkdir(parents=True, exist_ok=True)
        for item, fn in ((r_fx, nm), (rr, resnm)):
            if not (dst / fn).exists():
                subprocess.run([str(core.BINDER), 'extractmembers', item['binder'], str(dst),
                                str(dst / (fn + '-extract.json')), fn], check=True)
        nat = look['nr'].get(nm)
        if nat and r_fx is not nat and not (F / 'native' / nm).exists():
            (F / 'native').mkdir(exist_ok=True)
            subprocess.run([str(core.BINDER), 'extractmembers', nat['binder'], str(F / 'native'),
                            str(F / 'native' / (nm + '-extract.json')), nm], check=True)
        selected.append(dict(id=fid, path=str(dst / nm), resPath=str(dst / resnm),
                             member=r_fx['member'], resourceMember=rr['member'], sourceBinder=r_fx['binder']))
    core.save(F / 'selected.json', selected)
    core.save(F / 'missing.json', missing_fxr)
    if not selected:
        core.save(F / 'analysis.json', [])
        break
    subprocess.run(['node', str(wp_fxr.SCRIPT), str(WORK), 'analyze'], check=True)
    more = {s for x in core.load(F / 'analysis.json') for s in x['references']['sfx']} - port_roots - native_reused
    if not more:
        break
    port_roots |= more

fxr_start = int(RES['private-fxr']['start'])
fxr_mapping = {str(x['id']): fxr_start + k for k, x in enumerate(selected)}
core.save(F / 'scaled.json', [])
core.save(F / 'mapping.json', fxr_mapping)
print(f"  FXR mapping ({len(fxr_mapping)}): {fxr_mapping}, missing={missing_fxr}")

# Check private models / textures if any
if selected:
    # Ensure minimal batch.json exists for weaponport/fxr.mjs (reads absentSounds)
    if not (WORK / 'batch.json').exists():
        core.save(WORK / 'batch.json', {'pool': POOL, 'prefix': PREFIX, 'absentSounds': []})
    # Check if any model/texture needed by converted FXRs is missing from NR
    need_models = sorted({m for x in core.load(F / 'analysis.json') for m in x['resources']['models']})
    print(f"  FXR models referenced by converted FXRs: {need_models}")
    # Run fxr.mjs convert
    subprocess.run(['node', str(wp_fxr.SCRIPT), str(WORK), 'convert'], check=True)
else:
    core.save(F / 'converted.json', [])

# Collect sounds & missing textures/models from converted FXRs + native-reused FXRs!
fxr_sounds = set()
need_res = set()
for x in core.load(F / 'converted.json'):
    fxr_sounds.update(x['resources']['sounds'])
    res = x['resources']
    for t in res['textures']:
        typed = f's{t["resource"]:05d}_{t["type"]}.tpf'
        bare = f's{t["resource"]:05d}.tpf'
        need_res.add(typed if (typed.lower() in look['nr'] or typed.lower() in look['err']) else bare if (bare.lower() in look['nr'] or bare.lower() in look['err']) else typed)
    need_res |= {f's{m:05d}.flver' for m in res['models']} | {f's{a:05d}.anibnd' for a in res.get('anibnds', [])}
absent_res = sorted(n for n in need_res if n.lower() not in look['nr'])
core.save(F / 'resource-missing.json', absent_res)
core.save(F / 'private-models.json', [])
print(f"  Absent FXR resources in NR: {absent_res}")

# Also collect sounds from native-reused FXRs!
nr_rb_path = F / 'native-reuse/effect-readback.json'
if nr_rb_path.exists():
    audio_refs = F / 'native-reuse/fxr-audio.json'
    subprocess.run(['node', str(core.PORTKIT / 'effect_bank.mjs'), str(nr_rb_path), str(audio_refs)], check=True)
    fxr_sounds.update(int(sid) for sid, owners in core.load(audio_refs).items() if set(owners) & native_reused)
core.save(F / 'sounds.json', sorted(fxr_sounds))
core.save(WORK / 'extra-refs.json', {'fxr': sorted(fxr_roots), 'sounds': sorted([list(x) for x in tae_sounds])})
print(f"  FXR sounds: {len(fxr_sounds)}, TAE sounds: {len(tae_sounds)}")

# Remap FXR IDs in param-rows -> param-rows-final.json
fxr_remaps = 0
for r in rows_out:
    for f in r.get('fields', []):
        if str(f['after']) in fxr_mapping and wp_fxr.sfx_field(f['field']):
            f['after'] = fxr_mapping[str(f['after'])]
            fxr_remaps += 1
    dc = native_selected.get(r['table'], {}).get(str(r.get('donorRowId')), {}).get('cells', {})
    listed = {f['field'] for f in r.get('fields', [])}
    for k, v in dc.items():
        if k not in listed and wp_fxr.sfx_field(k) and str(v) in fxr_mapping:
            r.setdefault('fields', []).append({'field': k, 'before': v, 'after': fxr_mapping[str(v)]})
            fxr_remaps += 1
print(f"  Remapped {fxr_remaps} FXR fields in PARAM rows")

# Save PARAM plan & idmap
core.save(WORK / 'native-selected.json', native_selected)
core.save(WORK / 'param-rows.json', rows_out)
core.save(WORK / 'param-rows-final.json', rows_out)
core.save(WORK / 'param-modified-rows.json', modified_rows)
core.save(WORK / 'param-clone-rows.json', clone_rows)
core.save(WORK / 'param-definitions.json', defs_out)
core.save(WORK / 'sp-map.json', {str(k): v for k, v in sp_map.items()})

idmap = {
    'params': idmap_params,
    'external': {'fxr': fxr_mapping},
    'dropped': {f'SpEffectParam:{s}': 'ERR-only marker/junk dropped' for s in sorted(DROP_SP)},
}
core.save(WORK / 'idmap.json', idmap)

# ------------------------------------------------------------------------------
# 7. Produce parameters/regulation.bin via nr-regulation.exe apply!
# ------------------------------------------------------------------------------
defs_dir = core.P / 'tools/Nightreign-Regulation-CLI/dist/win-x64/schemas/NR/Defs'
out_dir = WORK / 'parameters'
out_dir.mkdir(exist_ok=True)

sat_counts = collections.Counter(r['id'] for r in sat_rows_all)
ops, recipe, types_cache = [], [], {}

def get_types(t):
    if t not in types_cache:
        xml_name = {'AtkParam_Pc': 'AtkParam', 'AtkParam_Npc': 'AtkParam', 'BehaviorParam_PC': 'BehaviorParam'}.get(t, t) + '.xml'
        root = ET.parse(defs_dir / xml_name)
        types_cache[t] = {re.split(r'[:\[ =]', f.attrib['Def'].split(' ', 1)[1])[0]: f.attrib['Def'].split(' ', 1)[0]
                          for f in root.findall('.//Field')}
    return types_cache[t]

# 7A. Added rows -> importRow into parameters/regulation.bin + PARAM_ROWS recipe
for r in rows_out:
    t, rid = r['table'], r['rowId']
    tmap = get_types(t)
    over = {f['field']: f['after'] for f in r.get('fields', [])}
    if t == 'SpEffectParam':
        over.pop('darkDiffence', None)
    if t == 'AtkParam_Pc':
        if 'unknown_5d' in over:
            over['unknown_9'] = over.pop('unknown_5d')
        over['unknown_9'] = 1
    for k in list(over.keys()):
        if k not in tmap:
            over.pop(k, None)
    for k, v in list(over.items()):
        if tmap.get(k) == 'dummy8' and isinstance(v, str):
            over[k] = list(base64.b64decode(v))
        if t == 'Bullet' and k == 'createLimitGroupId' and v == -1:
            over[k] = 255
    ops.append({
        'type': 'importRow', 'sourceRegulation': str(r['donor']), 'sourceParam': t, 'targetParam': t,
        'sourceRowId': r['donorRowId'], 'targetRowId': rid, 'targetRowName': r['afterName'],
        'insertion': 'sorted-by-id', 'fieldOverrides': over,
    })
    recipe.append({
        'table': t, 'rowId': rid, 'occurrence': 0, 'operation': 'added',
        'donor': str(out_dir / 'regulation.bin'), 'donorOccurrence': 0, 'afterName': r['afterName'],
    })

# 7B. cloneMatching rows -> cloneMatchingRow into parameters/regulation.bin + PARAM_ROWS recipe
for r in clone_rows:
    t, rid = r['table'], r['rowId']
    over = {f['field']: f['after'] for f in r.get('fields', [])}
    ops.append({
        'type': 'cloneMatchingRow', 'sourceRegulation': str(BASE_REG), 'sourceParam': t, 'targetParam': t,
        'sourceRowId': r['sourceRowId'], 'sourceFieldMatches': r['sourceSelector'],
        'targetRowId': rid, 'targetRowName': r['afterName'], 'allowDuplicateTargetId': True,
        'insertion': 'after-target-id-group', 'fieldOverrides': over,
    })
    occ = sat_counts[rid]
    sat_counts[rid] += 1
    recipe.append({
        'table': t, 'rowId': rid, 'occurrence': occ, 'operation': 'added',
        'donor': str(out_dir / 'regulation.bin'), 'donorOccurrence': occ,
        'afterName': r['afterName'], 'selector': r['selector'],
    })

# 7C. Modified rows -> directly in PARAM_ROWS recipe (ComponentReplay applies them natively!)
# Note: Perfume SAT 61500000..61530000 occurrence 0 is modified (503 -> 18200005), while cloneMatching adds occurrence 1 (18200006)!
# Make sure modified rows appear cleanly in recipe!
for r in modified_rows:
    recipe.append(r)

core.save(out_dir / 'apply.json', {
    'schemaVersion': 2, 'conflictPolicy': 'error',
    'expectedInputSha256': core.sha(BASE_REG), 'operations': ops,
})
print(f"\n=== RUNNING nr-regulation.exe apply ({len(ops)} ops) ===")
subprocess.run([
    str(core.P / 'tools/Nightreign-Regulation-CLI/dist/win-x64/nr-regulation.exe'), 'apply',
    '--input', str(BASE_REG), '--output', str(out_dir / 'regulation.bin'),
    '--config', str(out_dir / 'apply.json'), '--schema-dir', str(defs_dir),
    '--report', str(out_dir / 'readback.json'), '--force',
], check=True)
core.save(WORK / 'param-replay-rows.json', recipe)
print(f"STEP 4A COMPLETE! regulation.bin produced ({len(recipe)} replay rows, {len(fxr_mapping)} converted FXRs)")
