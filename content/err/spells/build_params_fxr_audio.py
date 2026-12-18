import collections
import copy
import json
import math
import re
import shutil
import subprocess
import sys
from pathlib import Path

P = Path(__file__).resolve().parents[3]
W = Path(__file__).resolve().parent
sys.path.insert(0, str(P / "tools/EldenNR-PortKit"))
sys.path.insert(0, str(P / "tools/EldenNR-PortKit/weaponport"))
sys.path.insert(0, str(P / "tools/EldenNR-ComponentReplay"))

import portkit as pk
import port_gates as pg
from core import BINDER, ER, ERR, Batch, load, save, sha
import fxr as wp_fxr
import audio as wp_audio

from local_batch import LocalBatch
b = LocalBatch(W)
err_reg = pk.Regulation("er", ERR / "regulation.bin")
er_reg = pk.Regulation("er", ER / "regulation.bin")
nr_reg = pk.Regulation("nr", b.effective("regulation.bin"))

# ---------------------------------------------------------------------------
# 1. Fetch all needed source & donor rows
# ---------------------------------------------------------------------------
err_want = {
    "Magic": {4723, 5060, 4640, 4320, 6432, 6441},
    "Bullet": set(range(210471000, 210471008)) | set(range(210471050, 210471061)) | {10464000, 210667000, 210667001, 10644100, 10644101, 10644110, 10644111},
    "AtkParam_Pc": {210471000, 210471001, 210471002, 210471050, 210471051, 210471052, 210667000, 64410, 64411},
    "SpEffectParam": {1506010, 1506001, 513100, 1464010, 1464000, 21430000, 21667000, 1644109, 1644119, 1644120, 1644126, 1644127, 1644128},
    "SpEffectVfxParam": {1506000, 21430000},
}
er_want = {
    "Magic": {2004710, 2004300, 2006670, 6441},
    "Bullet": set(range(210471000, 210471008)) | set(range(210471050, 210471061)) | {210667000, 210667001, 10644100, 10644101, 10644110, 10644111},
    "AtkParam_Pc": {210471001, 210471002, 210471051, 210471052, 210667000, 64410, 64411},
    "SpEffectParam": {21430000, 21667000},
    "SpEffectVfxParam": {21430000},
}
lim_donor_id = sorted(b.table("nr", "BulletCreateLimitParam").keys())[0]
nr_want = {
    "Magic": {4300, 4460, 4600, 4720, 6430, 6440, 12210000, 12210001},
    "EquipParamGoods": {12210000},
    "Bullet": {10472000, 10643000, 10644000, 10644010, 210471003, 210471004, 210471005},
    "AtkParam_Pc": {47200, 64410, 64411},
    "SpEffectParam": {1677000, 23000, 14000022, 1643000, 1644100, 1644101, 1644102, 1644103, 1644104, 1644105, 1644110, 1644111, 1644112, 1644113, 1644114, 1644115, 470, 475, 430, 19975},
    "SpEffectVfxParam": {1677000, 5304, 5360, 5362},
    "BulletCreateLimitParam": {lim_donor_id},
}
err_reg.fetch(err_want)
er_reg.fetch(er_want)
nr_reg.fetch(nr_want)
print("Using NR BulletCreateLimitParam donor:", lim_donor_id)

# ---------------------------------------------------------------------------
# 2. Allocate exact private IDs inside reserved blocks
# ---------------------------------------------------------------------------
# Magic & EquipParamGoods: 12310000..12310005
MAGIC_MAP = {
    4723: 12310000,  # Gravitational Missile
    5060: 12310001,  # Eclipsed Blade
    4640: 12310002,  # Silver Attunement
    4320: 12310003,  # Miriam's Vanishing
    6432: 12310004,  # Minor Erdtree
    6441: 12310005,  # Lord's Aid
}

# SpEffectParam: 12320000..12320010 (11 rows out of 35 reserved)
SPEFFECT_MAP = {
    1506010: 12320000,   # Eclipsed Blade weapon enchant (120s, spCategory=162)
    1506001: 12320001,   # Eclipsed Blade on-hit Deathblight buildup (25 -> native 70)
    513100:  12320002,   # Eclipsed Blade self Deathblight resist while active (0.8x)
    1464010: 12320003,   # Silver Attunement 60s self status buildup (1.12x) & def (0.88x)
    21430000: 12320004,  # Miriam's Vanishing camouflage (0.5s, stateInfo=8, private vfxId)
    21667000: 12320005,  # Minor Erdtree HoT tick (-9 HP / 0.25s, vfxId=5304, iconId=20011)
    1644109: 12320006,   # Lord's Aid self 120s +100 status resist (+ chains to 126..128)
    1644119: 12320007,   # Lord's Aid ally 180s +100 status resist (+ chains to 126..128)
    1644126: 12320008,   # Lord's Aid -50 Scarlet Rot relief (stateInfo=5)
    1644127: 12320009,   # Lord's Aid -50 Frostbite relief (stateInfo=260)
    1644128: 12320010,   # Lord's Aid -50 Madness relief (stateInfo=437)
}

# SpEffectVfxParam: 12350000..12350001 (2 rows out of 10 reserved)
VFX_MAP = {
    1506000:  12350000,  # Eclipsed Blade 9-size weapon enchant VFX
    21430000: 12350001,  # Miriam's Vanishing camouflage VFX (finishSfxId -> private 550002)
}

# Bullet: 12330000..12330025 (26 rows out of 45 reserved)
BULLET_MAP = {}
b_cur = 12330000
for bid in list(range(210471000, 210471008)) + list(range(210471050, 210471061)) + [10464000, 210667000, 210667001, 10644100, 10644101, 10644110, 10644111]:
    BULLET_MAP[bid] = b_cur
    b_cur += 1
assert b_cur <= 12330045

# AtkParam_Pc: 12340000..12340007 (8 rows out of 20 reserved)
ATK_MAP = {
    210471000: 12340000,  # Gravitational Missile travel 0-dmg carrier
    210471001: 12340001,  # Gravitational Missile uncharged pull (atkMag=30)
    210471002: 12340002,  # Gravitational Missile uncharged burst (atkMag=279)
    210471050: 12340003,  # Gravitational Missile charged travel 0-dmg carrier
    210471051: 12340004,  # Gravitational Missile charged pull (atkMag=40)
    210471052: 12340005,  # Gravitational Missile charged burst (atkMag=338)
    46400:     12340006,  # Silver Attunement self-target 0-dmg hit (cloned from NR 64410!)
    210667000: 12340007,  # Minor Erdtree aura 0-dmg friendly/self hit
}

LIMIT_MAP = {
    101: 190,  # Gravitational Missile (1 per caster)
    104: 191,  # Minor Erdtree (1 per caster; ER was 72, ERR was 104)
}

# Helper to build a PARAM_ROWS entry from an NR donor row + explicit field overrides
donor_reg_path = str(b.effective("regulation.bin"))
param_rows = []
param_defs = []

def add_row(table, row_id, donor_id, after_name, desired_cells, semantic_label=None):
    donor_row = nr_reg.get(table, donor_id)
    if donor_row is None:
        raise SystemExit(f"Missing NR donor {table}:{donor_id}")
    dc = donor_row["cells"]
    fields = []
    for k, v in desired_cells.items():
        if k not in dc:
            continue
        if dc[k] != v:
            fields.append(dict(field=k, after=v))
    param_rows.append(dict(
        table=table,
        rowId=row_id,
        operation="added",
        occurrence=0,
        allowedOccurrences=[0, 1],
        donor=donor_reg_path,
        donorRowId=donor_id,
        afterName=after_name,
        fields=fields,
    ))
    param_defs.append(dict(
        type=table,
        id=row_id,
        physicalPath="regulation.bin",
        definitionOwner=f"PARAM:{table}:{row_id}",
        semanticName=semantic_label or after_name,
        consumers=["Spells7 source-bound definition and reference closure in idmap.json"],
        remappable=False,
    ))

def copy_common(src_cells, nr_donor_cells, skip_keys=()):
    """Copy fields present in both source and NR donor, EXCEPT NR-only fields (which keep NR donor's values!)."""
    out = dict(nr_donor_cells)
    er_schema_keys = set(src_cells.keys())
    for k in er_schema_keys:
        if k in out and k not in skip_keys:
            out[k] = src_cells[k]
    return out

# ---------------------------------------------------------------------------
# 3. Build BulletCreateLimitParam (190, 191)
# ---------------------------------------------------------------------------
nr_lim_donor = nr_reg.get("BulletCreateLimitParam", lim_donor_id)["cells"]
for src_lim, dst_lim, nm in ((101, 190, "Gravitational Missile Limit"), (104, 191, "Minor Erdtree Limit")):
    c = dict(nr_lim_donor)
    c["limitNum_byGroup"] = 1
    c["isLimitEachOwner"] = 1
    add_row("BulletCreateLimitParam", dst_lim, lim_donor_id, f"[ERR Spells7] {nm}", c)

# ---------------------------------------------------------------------------
# 4. Build SpEffectVfxParam (12350000, 12350001)
# ---------------------------------------------------------------------------
# 12350000: Eclipsed Blade enchant VFX (cloned from NR 1677000 Order's Blade!)
c_vfx_eb = dict(nr_reg.get("SpEffectVfxParam", 1677000)["cells"])
c_vfx_eb.update({
    "midstSfxId": 2303171,  # will be remapped to 30200000 (with 30200000..30200008 contiguous!)
    "midstSeId": 450620,
    "effectType": 1,
    "isUseOffsetEnchantSfxSize": 1,
    "soulParamIdForWepEnchant": 10,
    "traceSfxIdOffsetType": 10,
    "enchantStartDmyId_0": 10300, "enchantEndDmyId_0": 10301,
    "enchantStartDmyId_1": 11300, "enchantEndDmyId_1": 11301,
    "enchantStartDmyId_2": 10310, "enchantEndDmyId_2": 10311,
    "enchantStartDmyId_3": 11310, "enchantEndDmyId_3": 11311,
    "enchantStartDmyId_4": 10320, "enchantEndDmyId_4": 10321,
    "enchantStartDmyId_5": 11320, "enchantEndDmyId_5": 11321,
    "enchantStartDmyId_6": 10330, "enchantEndDmyId_6": 10331,
    "enchantStartDmyId_7": 11330, "enchantEndDmyId_7": 11331,
})
# Keep NR 1677000's exact enchantEndDmyId_* values
for idx in range(8):
    c_vfx_eb[f"enchantStartDmyId_{idx}"] = nr_reg.get("SpEffectVfxParam", 1677000)["cells"][f"enchantStartDmyId_{idx}"]
    c_vfx_eb[f"enchantEndDmyId_{idx}"] = nr_reg.get("SpEffectVfxParam", 1677000)["cells"][f"enchantEndDmyId_{idx}"]
add_row("SpEffectVfxParam", 12350000, 1677000, "[ERR Spells7] SpEffectVfxParam:1506000", c_vfx_eb)

# 12350001: Miriam's Vanishing camouflage VFX (cloned from NR 5304 + ER 21430000)
c_vfx_mv = copy_common(er_reg.get("SpEffectVfxParam", 21430000)["cells"], nr_reg.get("SpEffectVfxParam", 5304)["cells"])
c_vfx_mv["finishSfxId"] = 550002  # remapped to private FXR
add_row("SpEffectVfxParam", 12350001, 5304, "[ERR Spells7] SpEffectVfxParam:21430000", c_vfx_mv)

# ---------------------------------------------------------------------------
# 5. Build SpEffectParam (12320000..12320010)
# ---------------------------------------------------------------------------
# 12320000: Eclipsed Blade weapon enchant (cloned from NR 1677000 Order's Blade)
c_sp_eb = dict(nr_reg.get("SpEffectParam", 1677000)["cells"])
c_sp_eb.update({
    "iconId": 20993,  # native in NR!
    "effectEndurance": 120,
    "motionInterval": 0.06,
    "cycleOccurrenceSpEffectId": 12320002,
    "atkOccurrenceSpEffectId": 12320001,
    "vfxId": 12350000,
    "darkAttackPower": 13,
    "darkAttackPowerRate": 1.015,
    "weakDmgRateB": 1,
    "bAdjustMagicAblity": 1,
    "bAdjustFaithAblity": 0,
    "spAttribute": 26,
})
add_row("SpEffectParam", 12320000, 1677000, "[ERR Spells7] SpEffectParam:1506010 Eclipsed Blade", c_sp_eb)

# 12320001: Eclipsed Blade on-hit Deathblight buildup (cloned from NR 23000!)
c_sp_eb_hit = dict(nr_reg.get("SpEffectParam", 23000)["cells"])
c_sp_eb_hit.update({
    "curseAttackPower": 25,
    "replaceSpEffectId": 70,  # native NR Deathblight proc
    "isUseStatusAilmentAtkPowerCorrect": 1,
})
add_row("SpEffectParam", 12320001, 23000, "[ERR Spells7] SpEffectParam:1506001 Deathblight Hit", c_sp_eb_hit)

# 12320002: Eclipsed Blade self Deathblight resist while active (cloned from NR 14000022!)
c_sp_eb_self = dict(nr_reg.get("SpEffectParam", 14000022)["cells"])
c_sp_eb_self.update({
    "iconId": 20066,  # native in NR!
    "effectEndurance": 0.1,
    "fireDamageCutRate": 1,
    "curseDefDamageRate": 0.8,
    "spEffectTextId_1": 0,
})
add_row("SpEffectParam", 12320002, 14000022, "[ERR Spells7] SpEffectParam:513100 Deathblight Resist", c_sp_eb_self)

# 12320003: Silver Attunement 60s self buff (cloned from NR 1643000 Blessing's Boon self buff, cleaned)
c_sp_sa = dict(nr_reg.get("SpEffectParam", 1643000)["cells"])
c_sp_sa.update({
    "iconId": 20928,  # imported from ERR SB_Status_ERR_01.layout
    "effectEndurance": 60,
    "motionInterval": 0,
    "changeHpPoint": 0,
    "changeHpRate": 0,
    "vfxId": 5362,  # native in NR!
    "spCategory": 20,
    "stateInfo": 0,
    "poisonDefDamageRate": 0.88,
    "diseaseDefDamageRate": 0.88,
    "bloodDefDamageRate": 0.88,
    "curseDefDamageRate": 0.88,
    "freezeDefDamageRate": 0.88,
    "sleepDefDamageRate": 0.88,
    "madnessDefDamageRate": 0.88,
    "poisonInflictRate": 1.12,
    "diseaseInflictRate": 1.12,
    "bloodInflictRate": 1.12,
    "frostInflictRate": 1.12,
    "sleepInflictRate": 1.12,
    "madnessInflictRate": 1.12,
    "curseInflictRate": 1.12,
    "playerHandValue": 3,
    "unknown_241b_3": 4,
    "spEffectTextId_1": 0,
})
add_row("SpEffectParam", 12320003, 1643000, "[ERR Spells7] SpEffectParam:1464010 Silver Attunement", c_sp_sa)

# 12320004: Miriam's Vanishing camouflage (cloned from NR 430 / 1643000 + ER 21430000)
c_sp_mv = copy_common(er_reg.get("SpEffectParam", 21430000)["cells"], nr_reg.get("SpEffectParam", 1643000)["cells"])
c_sp_mv.update({
    "iconId": -1,
    "effectEndurance": 0.5,
    "motionInterval": 0,
    "changeHpPoint": 0,
    "sightSearchEnemyRate": 0.5,
    "stateInfo": 8,
    "spCategory": 0,
    "vfxId": 12350001,
    "playerHandValue": 3,
    "unknown_241b_3": 4,
    "spEffectTextId_1": 0,
})
add_row("SpEffectParam", 12320004, 1643000, "[ERR Spells7] SpEffectParam:21430000 Miriam Camouflage", c_sp_mv)

# 12320005: Minor Erdtree HoT tick (cloned from NR 1643000 + ER 21667000)
c_sp_me = copy_common(er_reg.get("SpEffectParam", 21667000)["cells"], nr_reg.get("SpEffectParam", 1643000)["cells"])
c_sp_me.update({
    "iconId": 20011,  # native NR HP regen status icon!
    "effectEndurance": 0.5,
    "motionInterval": 0.25,
    "changeHpPoint": -9,
    "spCategory": 20,
    "stateInfo": 50,
    "vfxId": 5304,  # native NR!
    "playerHandValue": 3,
    "unknown_241b_3": 4,
    "spEffectTextId_1": 0,
})
add_row("SpEffectParam", 12320005, 1643000, "[ERR Spells7] SpEffectParam:21667000 Minor Erdtree Heal", c_sp_me)

# 12320006 & 12320007: Lord's Aid 120s self / 180s ally +100 status resistance + chains to 12320008..10
for src_sp, dst_sp, dur, lbl in ((1644109, 12320006, 120, "Self"), (1644119, 12320007, 180, "Ally")):
    c_la = dict(nr_reg.get("SpEffectParam", 1643000)["cells"])
    c_la.update({
        "iconId": 20409,  # imported from ERR SB_Status_00.layout
        "effectEndurance": dur,
        "motionInterval": 0,
        "changeHpPoint": 0,
        "changeHpRate": 0,
        "vfxId": 5360,  # native NR!
        "spCategory": 20,
        "stateInfo": 0,
        "changePoisonResistPoint": 100,
        "changeDiseaseResistPoint": 100,
        "changeBloodResistPoint": 100,
        "changeFreezeResistPoint": 100,
        "changeSleepResistPoint": 100,
        "changeMadnessResistPoint": 100,
        "replaceSpEffectId": 12320008,
        "playerHandValue": 3,
        "unknown_241b_3": 4,
        "spEffectTextId_1": 0,
    })
    add_row("SpEffectParam", dst_sp, 1643000, f"[ERR Spells7] SpEffectParam:{src_sp} Lord's Aid {lbl}", c_la)

# 12320008..12320010: Lord's Aid -50 Scarlet Rot / Frostbite / Madness buildup relief (cloned from NR 1644101!)
for src_sp, dst_sp, next_sp, fld, st_info in (
    (1644126, 12320008, 12320009, "diseaseAttackPower", 5),
    (1644127, 12320009, 12320010, "freezeAttackPower", 260),
    (1644128, 12320010, -1,       "madnessAttackPower", 437),
):
    c_rel = dict(nr_reg.get("SpEffectParam", 1644101)["cells"])
    c_rel.update({
        "poizonAttackPower": 0,
        "diseaseAttackPower": 0,
        "bloodAttackPower": 0,
        "freezeAttackPower": 0,
        "sleepAttackPower": 0,
        "madnessAttackPower": 0,
        fld: -50,
        "stateInfo": st_info,
        "replaceSpEffectId": next_sp,
    })
    add_row("SpEffectParam", dst_sp, 1644101, f"[ERR Spells7] SpEffectParam:{src_sp} Relief", c_rel)

# ---------------------------------------------------------------------------
# 6. Build AtkParam_Pc (12340000..12340007)
# ---------------------------------------------------------------------------
nr_atk_donor = nr_reg.get("AtkParam_Pc", 47200)["cells"]  # Gravity Well magic attack in NR!

def nr_corr(total_dmg, fp_cost):
    return min(round(total_dmg * 0.58, 2), round(10.4 * fp_cost, 2))

# Gravitational Missile 0-damage travel carriers (000, 050) + ER-damage hits (001, 002, 051, 052)
for src_atk, dst_atk, use_er in (
    (210471000, 12340000, False),
    (210471001, 12340001, True),
    (210471002, 12340002, True),
    (210471050, 12340003, False),
    (210471051, 12340004, True),
    (210471052, 12340005, True),
):
    sc = (er_reg if use_er else err_reg).get("AtkParam_Pc", src_atk)["cells"]
    c_atk = copy_common(sc, nr_atk_donor, skip_keys=("finalDamageRateId",))
    c_atk["finalDamageRateId"] = 0
    if not use_er:
        # 0-dmg carrier: ensure magic attribute (3), not ERR lightning (4)
        c_atk["atkAttribute"] = 3
        for df in ("atkPhys", "atkMag", "atkFire", "atkThun", "atkDark", "atkStam", "atkSuperArmor"):
            c_atk[df] = 0
        c_atk["ultimateChargeCorrection"] = 0
        c_atk["reviveDamageCorrection"] = 0
    else:
        dmg = float(c_atk["atkMag"])
        corr = nr_corr(dmg, 18)
        c_atk["ultimateChargeCorrection"] = corr
        c_atk["reviveDamageCorrection"] = corr
    add_row("AtkParam_Pc", dst_atk, 47200, f"[ERR Spells7] AtkParam_Pc:{src_atk}", c_atk)

# 12340006: Silver Attunement self-target 0-dmg hit -> direct clone of NR 64410 (Lord's Aid self hit)!
c_atk_sa = dict(nr_reg.get("AtkParam_Pc", 64410)["cells"])
add_row("AtkParam_Pc", 12340006, 64410, "[ERR Spells7] AtkParam_Pc:46400 Silver Attunement Self", c_atk_sa)

# 12340007: Minor Erdtree aura 0-dmg hit -> clone NR 64411 (ally+self friendly heal hit) with ER 210667000 flags
c_atk_me = dict(nr_reg.get("AtkParam_Pc", 64411)["cells"])
c_atk_me["AppearAiSoundId"] = 2030
c_atk_me["HitAiSoundId"] = 2130
add_row("AtkParam_Pc", 12340007, 64411, "[ERR Spells7] AtkParam_Pc:210667000 Minor Erdtree", c_atk_me)

# ---------------------------------------------------------------------------
# 7. Build Bullet (12330000..12330025)
# ---------------------------------------------------------------------------
def remap_bullet_refs(c):
    if c.get("atkId_Bullet") in ATK_MAP:
        c["atkId_Bullet"] = ATK_MAP[c["atkId_Bullet"]]
    for k in ("HitBulletID", "intervalCreateBulletId"):
        if c.get(k) in BULLET_MAP:
            c[k] = BULLET_MAP[c[k]]
    for k in ("spEffectIdForShooter", "spEffectId0", "spEffectId1", "spEffectId2", "spEffectId3", "spEffectId4"):
        if k in c and c[k] in SPEFFECT_MAP:
            c[k] = SPEFFECT_MAP[c[k]]
    if c.get("createLimitGroupId") in LIMIT_MAP:
        c["createLimitGroupId"] = LIMIT_MAP[c["createLimitGroupId"]]
    return c

nr_bul_grav = nr_reg.get("Bullet", 10472000)["cells"]
# Gravitational Missile 19 bullets (from ERR for homing/follow mechanics, with limit 190 & remapped child bullets/atks)
for bid in list(range(210471000, 210471008)) + list(range(210471050, 210471061)):
    sc = err_reg.get("Bullet", bid)["cells"]
    c_b = copy_common(sc, nr_bul_grav)
    remap_bullet_refs(c_b)
    add_row("Bullet", BULLET_MAP[bid], 10472000, f"[ERR Spells7] Bullet:{bid}", c_b)

# Silver Attunement self bullet (10464000 -> 12330019, donor NR 10643000 self heal bullet)
c_b_sa = copy_common(err_reg.get("Bullet", 10464000)["cells"], nr_reg.get("Bullet", 10643000)["cells"])
c_b_sa["isHitBothTeam"] = 1
remap_bullet_refs(c_b_sa)
add_row("Bullet", BULLET_MAP[10464000], 10643000, "[ERR Spells7] Bullet:10464000 Silver Attunement", c_b_sa)

# Minor Erdtree 2 bullets (210667000, 210667001 from ER vanilla for exact 30s / 3m radius / 0.45s tick!)
for bid in (210667000, 210667001):
    sc = er_reg.get("Bullet", bid)["cells"]
    c_b = copy_common(sc, nr_reg.get("Bullet", 10643000)["cells"])
    if bid == 210667001:
        c_b["createLimitGroupId"] = 191
        c_b["isHitBothTeam"] = 1  # ensures friendly + self hits cleanly like NR heal auras
    remap_bullet_refs(c_b)
    add_row("Bullet", BULLET_MAP[bid], 10643000, f"[ERR Spells7] Bullet:{bid} Minor Erdtree", c_b)

# Lord's Aid 4 bullets (10644100, 10644101, 10644110, 10644111 from ERR, donor NR 10643000)
for bid in (10644100, 10644101, 10644110, 10644111):
    sc = err_reg.get("Bullet", bid)["cells"]
    c_b = copy_common(sc, nr_reg.get("Bullet", 10643000)["cells"])
    remap_bullet_refs(c_b)
    add_row("Bullet", BULLET_MAP[bid], 10643000, f"[ERR Spells7] Bullet:{bid} Lord's Aid", c_b)

# ---------------------------------------------------------------------------
# 8. Build 6 Magic + 6 EquipParamGoods rows
# ---------------------------------------------------------------------------
SPELLS_SPEC = [
    dict(src=4723, dst=12310000, donor=4720, name="Gravitational Missile", zh="引力球",
         refType=240, icon=32046, mp=18, stam=29, mp_c=18, stam_c=38,
         ez=0, spCat=3, sub1=11, sub2=136, sortGrp=50, sparWep=33000000, rarity=2,
         aiJudge=nr_reg.get("Magic", 4720)["cells"]["aiUseJudgeId"],
         castSfx=551010, fireSfx=551011, effectSfx=551004,
         refs={1: (1, BULLET_MAP[210471000], 0), 5: (1, BULLET_MAP[210471050], 1)}),
    dict(src=5060, dst=12310001, donor=4460, name="Eclipsed Blade", zh="日蚀剑刃",
         refType=241, icon=32047, mp=25, stam=20, mp_c=0, stam_c=0,
         ez=0, spCat=3, sub1=40, sub2=136, sortGrp=10, sparWep=33000000, rarity=2,
         isEnchant=1, aiJudge=30010000,
         castSfx=523350, fireSfx=523351, effectSfx=-1,
         refs={1: (2, SPEFFECT_MAP[1506010], 0)}),
    dict(src=4640, dst=12310002, donor=4600, name="Silver Attunement", zh="银色调和",
         refType=242, icon=32048, mp=31, stam=40, mp_c=0, stam_c=0,
         ez=0, spCat=3, sub1=136, sub2=0, sortGrp=30, sparWep=33000000, rarity=2,
         enableRiding=1, aiJudge=20000000,
         castSfx=523580, fireSfx=200571001, effectSfx=200571000,
         refs={1: (1, BULLET_MAP[10464000], 0)}),
    dict(src=4320, dst=12310003, donor=4300, name="Miriam's Vanishing", zh="米丽安的消失",
         refType=243, icon=32049, mp=9, stam=10, mp_c=0, stam_c=0,
         ez=0, spCat=3, sub1=2, sub2=136, sortGrp=20, sparWep=33000000, rarity=2,
         aiJudge=12000000,
         castSfx=550000, fireSfx=550002, effectSfx=550002,
         refs={1: (2, 19975, 2), 2: (2, SPEFFECT_MAP[21430000], 0)}),
    dict(src=6432, dst=12310004, donor=6430, name="Minor Erdtree", zh="小黄金树",
         refType=244, icon=32050, mp=30, stam=30, mp_c=0, stam_c=0,
         ez=1, spCat=4, sub1=136, sub2=0, sortGrp=20, sparWep=34000000, rarity=3,
         aiJudge=20000000,
         castSfx=540010, fireSfx=540011, effectSfx=540014,
         refs={1: (1, BULLET_MAP[210667000], 0)}),
    dict(src=6441, dst=12310005, donor=6430, name="Lord's Aid", zh="王之疗愈",
         refType=245, icon=6058, mp=12, stam=10, mp_c=0, stam_c=0,
         ez=1, spCat=4, sub1=136, sub2=0, sortGrp=20, sparWep=34000000, rarity=1,
         enableRiding=1, isUseNoAttackRegion=1, aiJudge=20000000,
         castSfx=525090, fireSfx=525091, effectSfx=525094,
         refs={
             1: (1, BULLET_MAP[10644100], 0),
             2: (1, BULLET_MAP[10644101], 2),
             3: (1, BULLET_MAP[10644110], 2),
             4: (1, BULLET_MAP[10644111], 2),
         }),
]

cost_overrides = {}
goods_donor = nr_reg.get("EquipParamGoods", 12210000)["cells"]

for idx, sp in enumerate(SPELLS_SPEC):
    mc = dict(nr_reg.get("Magic", sp["donor"])["cells"])
    mc.update({
        "disableParam_NT": 0,
        "sortId": 4010 + idx * 10,
        "sortGroupId": sp["sortGrp"],
        "mp": sp["mp"],
        "stamina": sp["stam"],
        "mp_charge": sp["mp_c"],
        "stamina_charge": sp["stam_c"],
        "iconId": sp["icon"],
        "slotLength": 1,
        "requirementIntellect": 0,
        "requirementFaith": 0,
        "requirementLuck": 0,
        "analogDexterityMin": 10,
        "analogDexterityMax": 70,
        "overDexterity": 99,
        "ezStateBehaviorType": sp["ez"],
        "spEffectCategory": sp["spCat"],
        "refType": sp["refType"],
        "isEnchant": sp.get("isEnchant", 0),
        "isShieldEnchant": 0,
        "enableRiding": sp.get("enableRiding", 0),
        "disableRiding": 0,
        "isUseNoAttackRegion": sp.get("isUseNoAttackRegion", 0),
        "castSfxId": sp["castSfx"],
        "fireSfxId": sp["fireSfx"],
        "effectSfxId": sp["effectSfx"],
        "subCategory1": sp["sub1"],
        "subCategory2": sp["sub2"],
        "aiUseJudgeId": sp["aiJudge"],
        "enableSparringGrounds": 1,
        "sparringGroundsWeaponId": sp["sparWep"],
        "atkParamId": -1 if "atkParamId" in mc else 0,
    })
    # Check what Spells6 Magic rows have for atkParamId
    s6_m = nr_reg.get("Magic", 12210000)["cells"]
    if "atkParamId" in mc:
        mc["atkParamId"] = s6_m.get("atkParamId", 0)
    for slot_i in range(1, 11):
        cat_v, ref_v, con_v = sp["refs"].get(slot_i, (0, -1, 0))
        mc[f"refCategory{slot_i}"] = cat_v
        mc[f"refId{slot_i}"] = ref_v
        mc[f"consumeType{slot_i}"] = con_v
    add_row("Magic", sp["dst"], sp["donor"], f"[ERR Spells7] Magic:{sp['src']} {sp['name']}", mc)

    # Cost overrides for portkit.py check
    co = {"mp": sp["mp"], "stamina": sp["stam"]}
    if sp["mp_c"] > 0:
        co["mp_charge"] = sp["mp_c"]
    if sp["stam_c"] > 0:
        co["stamina_charge"] = sp["stam_c"]
    cost_overrides[f"Magic:{sp['dst']}"] = co

    # Companion same-ID EquipParamGoods row (goodsType = 5)
    gc = dict(goods_donor)
    gc["iconId"] = sp["icon"]
    gc["sortId"] = 309020 + idx
    gc["rarity"] = sp["rarity"]
    add_row("EquipParamGoods", sp["dst"], 12210000, f"[ERR Spells7] Goods:{sp['src']} {sp['name']}", gc)

save(W / "cost-overrides.json", cost_overrides)

# ---------------------------------------------------------------------------
# 9. Append MagicTableParam rows (matching Spells6's sorcery & incantation pools!)
# ---------------------------------------------------------------------------
s6_mt = load(W / "inspect/spells6-magictable.json")
sorc_pools = sorted({tid for tid, after in s6_mt if after and after.get("magicId") == 12210001})
inc_pools = sorted({tid for tid, after in s6_mt if after and after.get("magicId") == 12210000})
print(f"MagicTableParam pools: {len(sorc_pools)} sorcery pools, {len(inc_pools)} incantation pools")

nr_mt_full = b.table("nr", "MagicTableParam")
# Count existing occurrences per rowId in base regulation.bin using InspectParamRows or ParamRowBatch conventions:
# Wait: in PARAM_ROWS for multi-row tables (MagicTableParam), appending a new occurrence uses operation="added" with donorRowId=pool_id!

# Inspect base MagicTableParam occurrence counts via ParamMergeTool or portkit!
# Notice in Spells6 spec: occurrence, allowedOccurrences, donorRowId! Let's inspect exact occurrence counts of sorc_pools + inc_pools in base regulation.bin!
mt_probe_script = (
    '[Reflection.Assembly]::LoadFrom("' + str(P / 'tools/BinderMergeTool/bin/Release/net8.0/SoulsFormats.dll') + '")|Out-Null;'
    '[void][Runtime.InteropServices.NativeLibrary]::Load("' + str(P / 'tools/BinderMergeTool/bin/Release/net8.0/oo2core_9_win64.dll') + '");'
    '$bnd=[SoulsFormats.SFUtil]::DecryptERRegulation("' + str(b.effective("regulation.bin")) + '");'
    '$f=$bnd.Files|Where-Object{[IO.Path]::GetFileName($_.Name) -eq "MagicTableParam.param"};'
    '$p=[SoulsFormats.PARAM]::Read($f.Bytes);'
    '$c=@{};foreach($r in $p.Rows){$k=[string]$r.ID;if($c.ContainsKey($k)){$c[$k]++}else{$c[$k]=1}};'
    '$c|ConvertTo-Json -Compress'
)
mt_counts_raw = subprocess.run(["pwsh", "-NoProfile", "-Command", mt_probe_script], check=True, capture_output=True, text=True).stdout.strip()
mt_counts = {int(k): int(v) for k, v in json.loads(mt_counts_raw).items()}

for pool_id in sorc_pools:
    base_occ = mt_counts.get(pool_id, 0)
    if base_occ == 0:
        continue
    for j, (mid, zh_nm) in enumerate(((12310000, "引力球"), (12310001, "日蚀剑刃"), (12310002, "银色调和"), (12310003, "米丽安的消失"))):
        param_rows.append(dict(
            table="MagicTableParam",
            rowId=pool_id,
            operation="added",
            occurrence=base_occ + j,
            allowedOccurrences=list(range(base_occ + j, base_occ + j + 64)),
            afterName=f"[ERR Spells7] {zh_nm}",
            afterFields={
                "disableParam_NT": 1,
                "disableParamReserve1": 0,
                "disableParamReserve2": {"hex": "000000"},
                "magicId": mid,
                "chanceWeight": 100,
            },
        ))

for pool_id in inc_pools:
    base_occ = mt_counts.get(pool_id, 0)
    if base_occ == 0:
        continue
    for j, (mid, zh_nm) in enumerate(((12310004, "小黄金树"), (12310005, "王之疗愈"))):
        param_rows.append(dict(
            table="MagicTableParam",
            rowId=pool_id,
            operation="added",
            occurrence=base_occ + j,
            allowedOccurrences=list(range(base_occ + j, base_occ + j + 64)),
            afterName=f"[ERR Spells7] {zh_nm}",
            afterFields={
                "disableParam_NT": 1,
                "disableParamReserve1": 0,
                "disableParamReserve2": {"hex": "000000"},
                "magicId": mid,
                "chanceWeight": 100,
            },
        ))

# Save native-selected.json (donors lookup for fxr.py style field remapping)
native_selected = {}
for r in param_rows:
    t, did = r["table"], r.get("donorRowId")
    if did is not None and t in ("Magic", "Bullet", "AtkParam_Pc", "SpEffectParam", "SpEffectVfxParam", "EquipParamGoods", "BulletCreateLimitParam"):
        dr = nr_reg.get(t, did)
        if dr:
            native_selected.setdefault(t, {})[str(did)] = dr
save(W / "native-selected.json", native_selected)
save(W / "param-rows.json", param_rows)
save(W / "param-definitions.json", param_defs)

# ---------------------------------------------------------------------------
# 10. Build idmap.json (including native self-mappings & dropped ERR-only rows)
# ---------------------------------------------------------------------------
idmap = {
    "params": {
        "Magic": {str(k): v for k, v in MAGIC_MAP.items()},
        "EquipParamGoods": {str(k): v for k, v in MAGIC_MAP.items()},
        "SpEffectParam": {
            **{str(k): v for k, v in SPEFFECT_MAP.items()},
            # Intentional NR native reuse (avoids native-collision WARN & preserves native mechanics):
            "470": 470,
            "475": 475,
            "430": 430,
            "19975": 19975,
            "70": 70,
            "1644100": 1644100, "1644101": 1644101, "1644102": 1644102,
            "1644103": 1644103, "1644104": 1644104, "1644105": 1644105,
            "1644110": 1644110, "1644111": 1644111, "1644112": 1644112,
            "1644113": 1644113, "1644114": 1644114, "1644115": 1644115,
        },
        "SpEffectVfxParam": {
            **{str(k): v for k, v in VFX_MAP.items()},
            "5304": 5304,
            "5360": 5360,
            "5362": 5362,
        },
        "Bullet": {str(k): v for k, v in BULLET_MAP.items()},
        "AtkParam_Pc": {
            **{str(k): v for k, v in ATK_MAP.items()},
            "64410": 64410,
            "64411": 64411,
        },
        "BulletCreateLimitParam": {str(k): v for k, v in LIMIT_MAP.items()},
    },
    "external": {
        "icon": {
            "4000": 32046,  # ERR placeholder iconId on Magic rows
        },
        "refType": {
            "120": 240,
            "11": 241,
            "13": 242,
            "127": 243,
            "128": 244,
            "34": 245,
        },
    },
    "dropped": {
        "SpEffectParam": [
            1506000,  # ERR self-300-deathblight slot; NR weapon enchant uses refId1 -> 12320000 directly
            82, 83, 100082, 100083, 100084, 100085, 100086,  # ERR custom deathblight chain -> replaced by NR native 70
            1464000, 1464001,  # ERR cycle indirection -> folded into NR native *InflictRate on 12320003
            21667001, 476, 21667005, 21667006, 1399900,  # ERR faith-tier stateInfo=452 & stateInfo=3000 -> ER vanilla 21667000
            1644120, 1644121, 1644122, 1644123, 1644124, 1644125,  # ERR faith-tier resist indirection -> folded into 12320006/07
            1947230, 1929902, 1950600, 1929906, 1946400, 1943200, 1964320, 1929957, 1964410, 1929956,  # ERR slot 9/10 cast poise & FP refund
        ],
    },
}
save(W / "idmap.json", idmap)

# ---------------------------------------------------------------------------
# 11. FXR Discovery, Contiguous 2303171..2303179 Allocation, and NR Conversion
# ---------------------------------------------------------------------------
F = W / "fxr"
F.mkdir(exist_ok=True)
look = wp_fxr.lookup(b)
# Also index ERR sfxbnd_c0000.ffxbnd.dcx if present just in case!
err_c0000_sfx = ERR / "sfx/sfxbnd_c0000.ffxbnd.dcx"
if err_c0000_sfx.is_file():
    rep_c0 = F / "err-sfxbnd_c0000.ffxbnd.dcx-members.json"
    if not rep_c0.exists():
        b.run([BINDER, "memberlist", err_c0000_sfx, rep_c0, "shortname"], "fxr/list-err-c0000")
    for m in load(rep_c0)["Members"]:
        look["err"].setdefault(m["Name"].lower(), dict(binder=str(err_c0000_sfx), member=m))
save(F / "lookup.json", look)

def is_sfx_field(k):
    return wp_fxr.sfx_field(k) or k in ("castSfxId", "fireSfxId", "effectSfxId")

# Collect all FXR roots from:
# (a) Eclipsed Blade 9-size enchant family 2303171..2303179
# (b) TAE Type 96 FXRs (550000, 550001, 550002)
# (c) All param-rows SFX fields > 0 (including Magic castSfxId/fireSfxId/effectSfxId!)
enchant_family = list(range(2303171, 2303180))
roots = set(enchant_family) | {550000, 550001, 550002}
for r in param_rows:
    if "fields" not in r:
        continue
    dc = native_selected.get(r["table"], {}).get(str(r.get("donorRowId")), {}).get("cells", {})
    eff = dict(dc)
    for f in r["fields"]:
        eff[f["field"]] = f["after"]
    for k, v in eff.items():
        if isinstance(v, (int, float)) and int(v) >= 10000 and is_sfx_field(k):
            roots.add(int(v))

print("Initial FXR roots:", sorted(roots))

# Check which FXR roots are ALREADY native in NR (same ID in look['nr'] AND NR header byte == 1 AND same effect)!
from effect_bank import read_banks
from native_reuse import different_effects
cand_native = {fid for fid in roots if f"f{fid:09d}.fxr" in look["nr"] and fid not in enchant_family}
native_keep = set()
if cand_native:
    rb, _ = read_banks(pk, [b.effective("regulation.bin").parent], cand_native, F / "native-reuse")
    nr_valid = {fid for fid in cand_native if (rb["effects"].get(str(fid)) or {}).get("nrHeader") == 1}
    diff_fx = different_effects(pk, err_reg, rb["effects"], nr_valid, F / "native-reuse")
    native_keep = nr_valid - diff_fx
print("Native-reused FXRs in NR:", sorted(native_keep))
save(F / "native-reused.json", sorted(native_keep))

roots -= native_keep
save(F / "scaled.json", [])

while True:
    selected, missing_fxr = wp_fxr.select(b, look, roots)
    if missing_fxr:
        raise SystemExit(f"Missing FXR IDs in ERR/NR banks: {missing_fxr}")
    b.run(["node", wp_fxr.SCRIPT, W, "analyze"], "fxr/analyze")
    more = ({s for x in load(F / "analysis.json") for s in x["references"]["sfx"] if s >= 10000} - roots) - native_keep
    if not more:
        break
    roots |= more

# Assign private FXR IDs starting at 30200000, PINNING 2303171..2303179 FIRST to 30200000..30200008!
fxr_start = 30200000
fxr_mapping = {}
cur_fxr = fxr_start
for ef_id in enchant_family:
    fxr_mapping[str(ef_id)] = cur_fxr
    cur_fxr += 1
assert [fxr_mapping[str(ef_id)] for ef_id in enchant_family] == list(range(30200000, 30200009))

for x in selected:
    sid = str(x["id"])
    if sid not in fxr_mapping:
        fxr_mapping[sid] = cur_fxr
        cur_fxr += 1

assert cur_fxr <= 30200060, f"FXR count {cur_fxr - fxr_start} exceeds 60 reserved!"
print(f"Mapped {len(fxr_mapping)} private FXRs: {fxr_start}..{cur_fxr - 1}")
save(F / "mapping.json", fxr_mapping)

models = wp_fxr.private_models(b, look)
b.run(["node", wp_fxr.SCRIPT, W, "convert"], "fxr/convert")

# Remap param-rows.json -> param-rows-final.json
rows_final = copy.deepcopy(param_rows)
remap_cnt = 0
for r in rows_final:
    if "fields" not in r:
        continue
    dc = native_selected.get(r["table"], {}).get(str(r.get("donorRowId")), {}).get("cells", {})
    listed = {f["field"] for f in r["fields"]}
    for f in r["fields"]:
        if is_sfx_field(f["field"]) and str(f["after"]) in fxr_mapping:
            f["after"] = fxr_mapping[str(f["after"])]
            remap_cnt += 1
    for k, v in dc.items():
        if k not in listed and is_sfx_field(k) and str(v) in fxr_mapping:
            r["fields"].append(dict(field=k, after=fxr_mapping[str(v)]))
            remap_cnt += 1

save(W / "param-rows-final.json", rows_final)

# Update idmap.json external.fxr (include native_keep self-maps too!)
idmap["external"]["fxr"] = {
    **{k: v for k, v in fxr_mapping.items()},
    **{str(fid): fid for fid in sorted(native_keep)},
}
save(W / "idmap.json", idmap)

# Collect missing SFX resources & FXR sounds
need_res, fxr_sounds = set(), set()
for x in load(F / "converted.json"):
    fxr_sounds.update(x["resources"]["sounds"])
    res = x["resources"]
    for t in res["textures"]:
        typed = f"s{t['resource']:05d}_{t['type']}.tpf"
        bare = f"s{t['resource']:05d}.tpf"
        if typed.lower() in look["nr"] or typed.lower() in look["err"]:
            need_res.add(typed)
        elif bare.lower() in look["nr"] or bare.lower() in look["err"]:
            need_res.add(bare)
        else:
            need_res.add(typed)
    need_res |= {f"s{m:05d}.flver" for m in res["models"]} | {f"s{a:05d}.anibnd" for a in res.get("anibnds", [])}

priv_models = {f"s{v:05d}.flver": f"s{k:05d}.flver" for k, v in models.items()}
absent_res = sorted(n for n in need_res if n.lower() not in look["nr"] and n not in priv_models)
save(F / "resource-missing.json", absent_res)
wp_fxr.ship_models(b, look, [n for n in absent_res if n.lower().endswith(".flver")])
save(F / "private-models.json", [dict(target=t, source=s) for t, s in sorted(priv_models.items())])

native_rb = F / "native-reuse/effect-readback.json"
if native_rb.exists() and native_keep:
    audio_refs = F / "native-reuse/fxr-audio.json"
    b.run(["node", P / "tools/EldenNR-PortKit/effect_bank.mjs", native_rb, audio_refs], "fxr/native-audio")
    fxr_sounds.update(int(sid) for sid, owners in load(audio_refs).items() if set(owners) & native_keep)
save(F / "sounds.json", sorted(fxr_sounds))
print("FXR COMPLETE! Remaps:", remap_cnt, "Missing resources to ship:", absent_res, "FXR sounds:", sorted(fxr_sounds))

# ---------------------------------------------------------------------------
# 12. Build extra-refs.json (TAE Type 128/129 s-sounds + Bullet/VFX seId) and run Audio Closure!
# ---------------------------------------------------------------------------
# TAE SoundType=5 sounds from our 6 source TAE groups + Bullet seId (525022) + SpEffectVfx midstSeId (450620) + any Bullet seId_* > 0!
extra_s_sounds = {523000, 529970, 529971, 523004, 523411, 525400, 540010, 540015, 540016, 525022, 450620}
for r in rows_final:
    if r["table"] in ("Bullet", "SpEffectVfxParam"):
        dc = native_selected.get(r["table"], {}).get(str(r["donorRowId"]), {}).get("cells", {})
        eff = dict(dc)
        for f in r["fields"]:
            eff[f["field"]] = f["after"]
        for k, v in eff.items():
            if "seid" in k.lower() and isinstance(v, int) and v > 0:
                extra_s_sounds.add(v)

print("All extra s-bank sound IDs:", sorted(extra_s_sounds))
save(W / "extra-refs.json", dict(fxr=sorted(roots), sounds=[[5, sid] for sid in sorted(extra_s_sounds)]))

# Ensure batch.json includes ER DLC / vanilla soundbanks as fallback if needed
cfg = load(W / "batch.json")
er_sd_banks = []
for cand_bnk in [
    ER / "sd/enus/cs_main.bnk",
    ER / "sd/cs_smain.bnk",
    ER / "sd/enus/cs_main_dlc01.bnk",
    ER / "sd/cs_smain_dlc01.bnk",
    ER / "sd/enus/cs_dlc01.bnk",
    ER / "sd/cs_dlc01.bnk",
    ERR / "sd/enus/cs_main.bnk",
    ERR / "sd/cs_smain.bnk",
    ERR / "sd/enus/cs_main_dlc01.bnk",
    ERR / "sd/cs_smain_dlc01.bnk",
]:
    if cand_bnk.is_file():
        er_sd_banks.append(dict(name=str(cand_bnk.relative_to(cand_bnk.parents[1] if "enus" in str(cand_bnk) else cand_bnk.parent)), path=str(cand_bnk)))
# Also check cached unpacked ER original sd banks!
for cached_bnk in sorted((P / "tools/EldenNR-PortKit/cache/weaponport/er-original/sd").rglob("*.bnk")) if (P / "tools/EldenNR-PortKit/cache/weaponport/er-original/sd").exists() else []:
    er_sd_banks.append(dict(name=cached_bnk.name, path=str(cached_bnk)))
cfg["audioSourceBanks"] = er_sd_banks
save(W / "batch.json", cfg)
b = LocalBatch(W)

# Patch wp_audio's sub-event consumer inheritance so one-shot PlayEvent sub-events (Loop != 0) don't inherit parent loop Stop!
import wwise_runtime_graph as wr
wp_audio.wr = wr
_orig_audio_src = Path(wp_audio.__file__).read_text("utf-8")
assert "if sub_id not in (c['playEventId'], c['stopEventId']):" in _orig_audio_src
_patched_audio_src = _orig_audio_src.replace(
    "if sub_id not in (c['playEventId'], c['stopEventId']):",
    "if sub_id not in (c['playEventId'], c['stopEventId']) and any(wr.body(index[x])[0] == 'Sound' and dict(kv for p in wr.base_params(wr.body(index[x])[1]).get('node_initial_params', {}).get('prop_initial_values', []) for kv in p.items()).get('Loop') == 0 for x in wr.closure(index, [ab['external_id']])[0]):"
)
exec(compile(_patched_audio_src, wp_audio.__file__, "exec"), wp_audio.__dict__)
wp_audio.reservations = lambda batch: load(W / "ranges.json")
wp_audio.audio(b)
print("AUDIO CLOSURE COMPLETE!")
