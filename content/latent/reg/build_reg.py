"""Author all PARAM rows for Recluse abilities onto 2.8.1 regulation.bin.
Uses Nightreign-Regulation-CLI v0.3.0 (schemaVersion 2) + full zero-inversion validate & audit.
"""
import hashlib, json, os, subprocess, sys
from pathlib import Path

TASK = Path(__file__).resolve().parents[1]
BASE_REG = Path(os.environ.get("RL_BASE_REG", TASK / "base/regulation.bin"))
OUT_REG = Path(os.environ.get("RL_OUT_ROOT", TASK / "overlay")) / "regulation.bin"
REG_WORK = Path(os.environ.get("RL_REG_WORK", TASK / "reg"))
REG_WORK.mkdir(parents=True, exist_ok=True)
OUT_REG.parent.mkdir(parents=True, exist_ok=True)

NR_REG = Path(__file__).resolve().parents[3] / "tools/Nightreign-Regulation-CLI/dist/win-x64/nr-regulation.exe"
SCHEMA_DIR = Path(__file__).resolve().parents[3] / "tools/Nightreign-Regulation-CLI/dist/win-x64/schemas/NR/Defs"

base_sha = hashlib.sha256(BASE_REG.read_bytes()).hexdigest()
ops = []

def imp(param, src_id, dst_id, name, overrides=None):
    ops.append({
        "type": "importRow",
        "targetParam": param,
        "sourceParam": param,
        "sourceRowId": src_id,
        "targetRowId": dst_id,
        "targetRowName": name,
        "insertion": "sorted-by-id",
        "fieldOverrides": overrides or {},
    })

def clone_dup(param, row_id, matches, name, overrides):
    ops.append({
        "type": "cloneMatchingRow",
        "targetParam": param,
        "sourceParam": param,
        "sourceRowId": row_id,
        "sourceFieldMatches": matches,
        "targetRowId": row_id,
        "targetRowName": name,
        "allowDuplicateTargetId": True,
        "insertion": "after-target-id-group",
        "fieldOverrides": overrides,
    })

ALL_HEROES = {
    "allowWylder": 1, "allowGuardian": 1, "allowIroneye": 1, "allowDuchess": 1, "allowRaider": 1,
    "allowRevenant": 1, "allowRecluse": 1, "allowExecutor": 1, "allowScholar": 1, "allowUndertaker": 1,
}
RECLUSE_ONLY = {
    "allowWylder": 0, "allowGuardian": 0, "allowIroneye": 0, "allowDuchess": 0, "allowRaider": 0,
    "allowRevenant": 0, "allowRecluse": 1, "allowExecutor": 0, "allowScholar": 0, "allowUndertaker": 0,
}

# ============================================================================
# 1. Six Latent Ability Cards (8972240..8972245)
#    SpEffectParam + EquipParamGoods + PermanentBuffParam + AttachEffectParam
# ============================================================================
CARDS = [
    # (id, label, donor, rarity, icon_goods, icon_pbuf, icon_sp, sp_cat, hero_flags, pools, only_class, event_flag)
    (8972240, "[Gold Ability] Blood Star Oath", 8972180, 3, 32017, 32018, 32019, 0, ALL_HEROES,
     [4200600, 4299040, 16511002], 0, 0),  # stackable (spCategory=0 allows multiple copies; no exclusion flag)
    (8972241, "[Ability] Carian Oath", 8972160, 2, 32011, 32012, 32013, 20, ALL_HEROES,
     [4200000, 4200300, 4200302, 4200680, 4299050, 16511001], 0, 19530170),
    (8972242, "[Gold Ability] All-Knowing Oath", 8972180, 3, 22980, 23980, 32019, 20, ALL_HEROES,
     [4200600, 4299040, 16511002], 0, 19530171),  # Staff/Seal ownership gated in Core
    (8972243, "[Recluse Gold] Element Overload", 8972180, 3, 21267, 21267, 32019, 20, RECLUSE_ONLY,
     [4200600, 4299040, 16511002], 7, 19530172),
    (8972244, "[Recluse Ability] Improved Magic Cocktails", 8972192, 2, 32026, 32027, 32028, 20, RECLUSE_ONLY,
     [4200000, 4200300, 4200302, 4200680, 4299050, 16511001], 7, 19530173),
    (8972245, "[Recluse Ability] Quest: Path of the Witch", 8972193, 2, 32029, 32030, 32031, 20, RECLUSE_ONLY,
     [4200000, 4200300, 4200302, 4200680, 4299050, 16511001], 7, 19530174),
]


# no damage at all, only the 1.35x areas. Every Magic Cocktail hit carries AtkParam tag 122 (技艺; Recluse's skill is the
# cocktail), so the card SpEffect itself boosts tag 122 like the native skill-damage cards (8972033: rates on the card row,
# magicSubCategoryChange1 122). x1.2.
COCKTAIL_DAMAGE = 1.2
CARD_SP_EXTRA = {
    8972244: {**{f: COCKTAIL_DAMAGE for f in ("physicsAttackRate", "magicAttackRate", "fireAttackRate",
                                               "thunderAttackRate", "darkAttackRate")},
              "magicSubCategoryChange1": 122},
}

for cid, label, donor, rarity, ic_g, ic_p, ic_s, sp_cat, hflags, pools, only_cls, eflag in CARDS:
    imp("SpEffectParam", donor, cid, label, {
        "iconId": ic_s,
        "spCategory": sp_cat,
        "saveCategory": 10,
        "isDisableNetSync": 0,
        "effectEndurance": -1.0,
        "spEffectTextId_1": cid,
        "bCurrHPIndependeMaxHP": 0,
        **CARD_SP_EXTRA.get(cid, {}),
    })
    imp("EquipParamGoods", donor, cid, label, {
        "iconId": ic_g,
        "rarity": rarity,
        "vagrantItemLotId": cid,
        "carrySpEffectId": -1,
    })
    imp("PermanentBuffParam", donor, cid, label, {
        "spEffectId": cid,
        "iconId": ic_p,
    })
    ae_over = {
        "passiveSpEffectId_1": cid,
        "attachTextId": cid,
        "isPersistentEffect": 1,
        "statusIconId": ic_s,
        **hflags,
    }
    if donor in (8972160, 8972193):
        ae_over["overrideBaseEffectId"] = cid
        ae_over["overrideEffectId"] = cid
    imp("AttachEffectParam", donor, cid, label, ae_over)

    for pid in pools:
        match_item = 8972180 if pid in (4200600, 4299040, 16511002) else 8972192
        clone_dup("ItemTableParam", pid, {"itemId": match_item}, label, {
            "itemCategory": 1,
            "itemId": cid,
            "chanceWeight": 100,
            "quantity": 1,
            "onlyForClass": only_cls,
            "eventFlagId": eflag,
        })

# ============================================================================
# 2. Staff & Sacred Seal Held-Only Weapon Affix (8885300 / 8885301)
# ============================================================================
imp("SpEffectParam", 8884300, 8885300, "[Weapon] Uninterruptible Casting", {
    "stateInfo": 0,
    "spCategory": 20,
    "isDisableNetSync": 0,
    "bCurrHPIndependeMaxHP": 0,
})
# poise in NR SpEffects is toughnessDamageCutRate
# (poise damage taken x rate): the mod's casting row 18670026 (NRCastBlessing, 0.5) and the Undertaker relic buff
# 7037101 (0) use it; the previous defFlickPower 90 did nothing. Donor = 18670026, damage cuts back to 1.0, no glow/icon/text.
# 0.1 = poise damage taken x0.1 (about 10x poise) while casting.
imp("SpEffectParam", 18670026, 8885301, "[Weapon] Uninterruptible Casting - Poise x10 While Casting", {
    "iconId": -1,
    "secondaryIconId": -1,
    "effectEndurance": 0.6,
    "spCategory": 0,
    "vfxId": -1,
    "toughnessDamageCutRate": 0.1,
    "spEffectTextId_1": -1,
    "spEffectTextId_2": -1,
    "slashDamageCutRate": 1.0,
    "blowDamageCutRate": 1.0,
    "thrustDamageCutRate": 1.0,
    "neutralDamageCutRate": 1.0,
    "magicDamageCutRate": 1.0,
    "fireDamageCutRate": 1.0,
    "thunderDamageCutRate": 1.0,
    "darkDamageCutRate": 1.0,
    "isDisableNetSync": 0,
})
imp("AttachEffectParam", 8884300, 8885300, "[Weapon] Uninterruptible Casting", {
    "passiveSpEffectId_1": 8885300,
    "compatibilityId": 8885300,
    "attachTextId": 8885300,
    "isPersistentEffect": 0,  # Held-only!
    "statusIconId": 20008,
    "overrideBaseEffectId": 8885300,
    "overrideEffectId": 5,
    **ALL_HEROES,
})

# Add 8885300 ONLY to Staff & Sacred Seal AttachEffectTableParam pools
# Pick a verified unique anchor row in each table (8100100 is in all 12 weapon tables; 8885200 is in 603000200)
STAFF_SEAL_TABLES = [
    (501400000, 8100100, 100), (501400100, 8100100, 100), (501400200, 8100100, 100), (501400300, 8100100, 100),
    (501500000, 8100100, 100), (501500100, 8100100, 100), (501500200, 8100100, 100),
    (505400100, 8100100, 100), (505400200, 8100100, 100), (505400300, 8100100, 100),
    (505500100, 8100100, 100), (505500200, 8100100, 100),
    (603000200, 8885200, 100),
]
for tid, anchor_ae, wt in STAFF_SEAL_TABLES:
    clone_dup("AttachEffectTableParam", tid, {"attachEffectId": anchor_ae},
              "[Weapon] Uninterruptible Casting (Staff/Seal)", {
                  "attachEffectId": 8885300,
                  "chanceWeight": wt,
                  "chanceWeight_dlc": -1,
              })

# ============================================================================
# 3. 血星的盟誓 (8972240) — Runtime SpEffect / Behavior / Bullet / AtkParam_Pc
# ============================================================================
# 15 s -> 20 s
imp("SpEffectParam", 8972180, 8973200, "[Blood Star Oath] 20s Post-Ult Window", {
    "iconId": 20504,
    "effectEndurance": 20.0,
    "spCategory": 0,
    "saveCategory": -1,
    "isDisableNetSync": 0,
    "spEffectTextId_1": -1,
    "bCurrHPIndependeMaxHP": 0,
})
imp("SpEffectParam", 915, 8973206, "[Blood Star Oath] Bleed +26", {
    "bloodAttackPower": 26,
    "effectEndurance": 1.0,
    "isDisableNetSync": 0,
})
for tier in range(1, 6):
    # Stack count markers (8973271..8973275) kept synced by Core
    imp("SpEffectParam", 8972180, 8973270 + tier, f"[Blood Star Oath] Stack Marker {tier}", {
        "iconId": -1,
        "effectEndurance": -1.0,
        "spCategory": 0,
        "saveCategory": -1,
        "isDisableNetSync": 0,
        "spEffectTextId_1": -1,
        "bCurrHPIndependeMaxHP": 0,
    })

# the stars are now the Blood Star Slicer's own split stars (ERR2304 sorcery
# 4960, bullets 99662005-99662011, FXR 98969119 star / 98969120 hit), not a recoloured Stars of Ruin.
# Slicer: right star 005 (out at -45°) -> 006 (pause, re-aim) -> 007 (curving homing star) -> 011 (hit, magic + bleed);
# left star 008 (+45°) -> 009 -> 010 -> 011. No slash (003/004) and no self-bleed (99664010).
# Emitters: right R1..R3 = 8973201..8973203 (1..3 stars), left L1..L2 = 8973204..8973205 (1..2 stars), L3 = 8973207;
# tier n fires n+1 stars = R(floor((n+2)/2)) + L(floor((n+1)/2)), 2..6 stars.
BLOOD_EMIT = [  # (sp, beh/bullet, donor bullet, count, first angle, step, side)
    (8973201, 9795001, 99662005, 1, -45, 0, "R"),
    (8973202, 9795002, 99662005, 2, -30, -30, "R"),
    (8973203, 9795003, 99662005, 3, -25, -20, "R"),
    (8973204, 9795004, 99662008, 1, 45, 0, "L"),
    (8973205, 9795005, 99662008, 2, 30, 30, "L"),
    (8973207, 9795017, 99662008, 3, 25, 20, "L"),
]
for sp, bid, donor, n, a0, step, side in BLOOD_EMIT:
    imp("SpEffectParam", 8972182, sp, f"[Blood Star Oath] Emit {side}{n} Blood Star(s)", {
        "effectEndurance": 0.25,
        "motionInterval": 0.5,
        "behaviorId": bid,
        "spCategory": 0,
        "stateInfo": 275,
        "dmypolyId": 210,
        "vfxId": -1,
        "isDisableNetSync": 0,
    })
    imp("BehaviorParam_PC", 8972180, bid, f"[Blood Star Oath] Salvo {side}{n}", {"refType": 1, "refId": bid})
    imp("Bullet", donor, bid, f"[Blood Star Oath] Slicer Star Launch {side}x{n}", {
        "atkId_Bullet": 1,          # look-only (the slicer's 99663002 pass damage dropped)
        "spEffectId0": -1,
        "spEffectId1": -1,
        "numShoot": n,
        "shootAngle": a0,
        "shootAngleInterval": step,
        # random yaw / pitch per star (degrees, like 1400+ native bullets)
        # and a little random launch length, so the stars scatter before they re-aim.
        "shootAngleYMaxRandom": 40.0,
        "shootAngleXMaxRandom": 25.0,
        "lifeRandomRange": 0.04,
        "HitBulletID": 9795006 if side == "R" else 9795007,
    })
imp("Bullet", 99662006, 9795006, "[Blood Star Oath] Slicer Star Pause R", {"HitBulletID": 9795008})
imp("Bullet", 99662009, 9795007, "[Blood Star Oath] Slicer Star Pause L", {"HitBulletID": 9795015})
imp("Bullet", 99662007, 9795008, "[Blood Star Oath] Slicer Star Homing R", {"HitBulletID": 9795016})
imp("Bullet", 99662010, 9795015, "[Blood Star Oath] Slicer Star Homing L", {"HitBulletID": 9795016})
imp("Bullet", 99662011, 9795016, "[Blood Star Oath] Slicer Star Hit", {
    "atkId_Bullet": 9795001,
    "spEffectId0": 8973206,
})
imp("AtkParam_Pc", 99663001, 9795001, "[Blood Star Oath] Blood Star Hit (cat 250)", {
    "subCategory1": 250,
    "atkMag": 70,
    "ultimateChargeCorrection": 10,
})

# ============================================================================
# 4. 卡利亚的盟誓 (8972241) — Enchants (+45, 12s), FP Restore (+6), 24m Swing-Following Blade Waves
# ============================================================================
for sid, donor, nm, fld in [
    (8973210, 7035703, "[Carian Oath] Right Magic +45 (12s)", "magicAttackPower"),
    (8973211, 7035707, "[Carian Oath] Right Fire +45 (12s)", "fireAttackPower"),
    (8973212, 7035711, "[Carian Oath] Right Lightning +45 (12s)", "thunderAttackPower"),
    (8973213, 7035715, "[Carian Oath] Right Holy +45 (12s)", "darkAttackPower"),
]:
    imp("SpEffectParam", donor, sid, nm, {
        "effectEndurance": 12.0,
        fld: 45,
        "spCategory": 162,
        "isDisableNetSync": 0,
    })

imp("SpEffectParam", 706000, 8973214, "[Carian Oath] Melee Hit Restore +6 FP", {
    "effectEndurance": 0.0,
    "motionInterval": 0.0,
    "changeMpPoint": -6,
    "replaceSpEffectId": -1,
    "cycleOccurrenceSpEffectId": -1,
    "stateInfo": 0,
    "vfxId": -1,
    "isDisableNetSync": 0,
})

# the probe / wave now come from TAE Type2 events inside the moves
# (tae/build_tae.py: heavy 0305xx/0325xx, counters 030700/032700, last R1 of the combo; every Type1 window), StateInfo 2401.
# 8973264 carries StateInfo 2401 while the card is held (HKS adds / clears it; synced so replicas match).
# The SpEffect route (8973215 driver, 8973216 probe on BODY dummy 120 = feet, 8973217 wave) is gone.
imp("SpEffectParam", 8972161, 8973264, "[Carian Oath] Blade Wave Gate (StateInfo 2401)", {
    "effectEndurance": -1.0,
    "stateInfo": 2401,
    "saveCategory": -1,
    "isDisableNetSync": 0,
})

# the swing check was native SpEffect 31 (counter frames), which
# 78 of 192 weapon movesets never add (Rellana's Twin Blades a60: 0 of 100 attacks). tae/build_tae.py adds this private marker
# (Type 66, 0.1 s) at every Type1 window of every 030000-039999 attack that has no SpEffect 31; HKS reads 31 OR 8973265.
# Donor = 31 without its effects (thrust cut 1.1, stateInfo 110).
imp("SpEffectParam", 31, 8973265, "[Blood Star Oath] Swing Marker (TAE, no effect)", {
    "thrustDamageCutRate": 1.0,
    "stateInfo": 0,
})

# Local catalyst-hand markers synced by Core (8973260=R-Staff, 8973261=L-Staff, 8973262=R-Seal, 8973263=L-Seal)
for sid, nm in [
    (8973260, "[RecluseLatent] Right Hand Staff Held Marker"),
    (8973261, "[RecluseLatent] Left Hand Staff Held Marker"),
    (8973262, "[RecluseLatent] Right Hand Seal Held Marker"),
    (8973263, "[RecluseLatent] Left Hand Seal Held Marker"),
]:
    imp("SpEffectParam", 8972180, sid, nm, {
        "iconId": -1,
        "effectEndurance": -1.0,
        "spCategory": 0,
        "saveCategory": -1,
        "spEffectTextId_1": -1,
        "isDisableNetSync": 1,
        "bCurrHPIndependeMaxHP": 0,
    })

# TAE judges 9705 / 9706 -> 9xxx table fallback rows (suffix 705/706 unused for every variation; reserved id-check-)
imp("BehaviorParam_PC", 900000702, 900000705, "[Carian Oath] judge 705 -> Bullet 9795009 (blade-tip probe)",
    {"behaviorJudgeId": 705, "refType": 1, "refId": 9795009})
imp("BehaviorParam_PC", 900000703, 900000706, "[Carian Oath] judge 706 -> Bullet 9795010 (wave root)",
    {"behaviorJudgeId": 706, "refType": 1, "refId": 9795010})
imp("Bullet", 9790000, 9795009, "[Carian Oath] Swing Tip Probe", {})

CARIAN_WAVES = [
    # (bid, atk_id, donor_bul, sfx, hit_sfx, dmg_field, sp_attr, name)
    (9795010, 9795011, 9790011, 9795132, 450874, "atkMag",  10, "[Carian Oath] Blade Wave Root (Magic)"),
    (9795011, 9795011, 9790011, 9795132, 450874, "atkMag",  10, "[Carian Oath] Blade Wave Magic (24m)"),
    (9795012, 9795012, 9790015, 9795133, 9795137, "atkFire", 11, "[Carian Oath] Blade Wave Fire (24m)"),
    (9795013, 9795013, 9790001, 9795134, 9795138, "atkThun", 12, "[Carian Oath] Blade Wave Lightning (24m)"),
    (9795014, 9795014, 9790014, 9795135, 9795139, "atkDark", 13, "[Carian Oath] Blade Wave Holy (24m)"),
    # plain 气刃 = weapon master's physical slash look 440082, roll-following copy
    (9795019, 9795019, 9790010, 9795136, 440083, None, 0, "[Carian Oath] Blade Wave Plain (24m)"),
]
# GF rolled every wave (log 16-71 deg) but the
# native looks 450872 / 450232 / 440082 / 440640 keep parts on the camera plane or position-only children, so the main


# 9795137 fire / 9795138 lightning / 9795139 holy (magic keeps 450874, plain 440083).
# fired from TAE the wave is a weapon attack (weapon AR x corrections; flat values ignored), so one row for all
# elements, category 250 only. Donor = weapon master wave atk 9790001. 50% -> 80%.
# one row per element, corrections 100
# (= the weapon's full attack power incl. enchants/buffs); GF HookAr (RecluseLatentGf.h, damage function 0x1406C3200) turns
# each hit into 50% x that total + 30, all in the row's element (9795019 plain = physical). Without the hook: 100% weapon types.
WAVE_ATKS = [
    (9795011, "Magic"), (9795012, "Fire"), (9795013, "Lightning"), (9795014, "Holy"), (9795019, "Plain/Physical"),
]
for aid, el in WAVE_ATKS:
    imp("AtkParam_Pc", 9790001, aid, f"[Carian Oath] Blade Wave Atk {el} (GF: 50% weapon AR + 30, cat 250)", {
        "atkPhysCorrection": 100, "atkMagCorrection": 100, "atkFireCorrection": 100, "atkThunCorrection": 100, "atkDarkCorrection": 100,
        "subCategory1": 250, "subCategory2": 0, "subCategory3": 0, "subCategory4": 0, "subCategory5": 0,
        "atkSuperArmor": 9.0,
    })
for bid, aid, dbul, sfx, hsfx, dfld, sattr, nm in CARIAN_WAVES:
    imp("Bullet", dbul, bid, nm, {
        "atkId_Bullet": aid,
        "sfxId_Bullet": sfx,
        "sfxId_Hit": hsfx,
        "life": 0.78,
        "dist": 26.0,
        "initVellocity": 32.0,
        "maxVellocity": 32.0,
        "minVellocity": 32.0,
        "hitRadius": 0.45,
        "hitRadiusMax": 0.55,
        "isPenetrateChr": 1,
        "isPenetrateObj": 1,
    })

# ============================================================================
# 5. 百智的盟誓 (8972242) — Staff Glintblades + Sacred Seal Golden Lightning
# ============================================================================
imp("SpEffectParam", 8972182, 8973220, "[All-Knowing Oath] Staff Homing Glintblades", {
    "effectEndurance": 0.25,
    "motionInterval": 0.5,
    "behaviorId": 9795020,
    "spCategory": 0,
    "stateInfo": 275,
    "dmypolyId": 220,
    "vfxId": -1,
    "isDisableNetSync": 0,
})
imp("SpEffectParam", 8972182, 8973221, "[All-Knowing Oath] Seal Golden Lightning", {
    "effectEndurance": 0.25,
    "motionInterval": 0.5,
    "behaviorId": 9795022,
    "spCategory": 0,
    "stateInfo": 275,
    "dmypolyId": 210,
    "vfxId": -1,
    "isDisableNetSync": 0,
})
imp("BehaviorParam_PC", 8972180, 9795020, "[All-Knowing Oath] Glintblades", {"refType": 1, "refId": 9795020})
imp("BehaviorParam_PC", 8972180, 9795022, "[All-Knowing Oath] Golden Lightning", {"refType": 1, "refId": 9795022})

# Magic Glintblade visuals instead of the
# orbiting Little Crystal arch. 5 look-only hover blades (10439000 sfx 523092) appear at dummy 220; GF spreads them into
# an arc above the shoulders by spawn order (RecluseLatentGf.h). On expiry each fires the native Magic Glintblade shot
# (10439003 sfx 523093) at the auto-homing target picked when the root launched. Hover = atk 1 (never stops on an enemy
# hugging the player) + launch condition 0 (a hover that touches a wall still fires its shot).
# one blade above the head; magic 75 x5 -> 200 x1.
imp("AtkParam_Pc", 12982029, 9795020, "[All-Knowing Oath] Glintblade Atk (cat 250)", {
    "subCategory1": 250,
    "atkMag": 200,
    "atkSuperArmor": 3.0,
    "dmgLevel": 1,
})
imp("Bullet", 10439000, 9795020, "[All-Knowing Oath] Glintblade Hover", {
    "atkId_Bullet": 1,
    "numShoot": 1,
    "life": 0.6,
    "HitBulletID": 9795021,
    "launchConditionType": 0,
})
imp("Bullet", 10439003, 9795021, "[All-Knowing Oath] Glintblade Phalanx Shot", {
    "atkId_Bullet": 9795020,
})

imp("AtkParam_Pc", 69300, 9795022, "[All-Knowing Oath] Golden Lightning Atk (cat 250)", {
    "subCategory1": 250,
    "atkThun": 175,
    "atkDark": 75,
    "atkSuperArmor": 10.0,
    "dmgLevel": 2,
})
imp("Bullet", 10693000, 9795022, "[All-Knowing Oath] Golden Bolt Seek 1", {"HitBulletID": 9795023})
imp("Bullet", 10693001, 9795023, "[All-Knowing Oath] Golden Bolt Seek 2", {"HitBulletID": 9795024})
imp("Bullet", 10693002, 9795024, "[All-Knowing Oath] Golden Bolt Strike", {"atkId_Bullet": 9795022, "sfxId_Bullet": 525562, "HitBulletID": 9795025})
imp("Bullet", 10693003, 9795025, "[All-Knowing Oath] Golden Bolt Follow", {"atkId_Bullet": 9795022, "HitBulletID": -1})

# ============================================================================
# 6. 【隐士】元素超载 (8972243) — partners are cast WITH the cocktail, native rows and values


#    GF (RecluseLatentGf.h OnCreate / AfterCreate) creates the partner root from the cast's own request: Gravity 10802000 <->
#    Rod 10802200, Breath -> Cold Storm 10802300 + 10802301, Cold Storm -> ring breath. The breath roots 10802100 / 10802101
#    become the 12-way rings below (atk 82100 / 82111 unchanged); 7A owners get the 1.35x ring (same fields as 9795117 / 9795118).
# The hit-triggered chain copies (bullets 9795034..9795077, atks 9795030..9795039, emitters 8973231..8973233) are gone.
# ============================================================================
# the native breath rows have
# isSyncBulletCulcDumypolyPos 1 (re-aimed along the cast dummy while the 2.3 s Type64 event lasts), which every native full
# ring (2096, 2920, 1262782.. 12-way) has at 0. The rings now launch free in their own directions.
# cocktails a partner triggers deal x0.7; the cast itself
# stays native. Every partner chain gets private copies of the native rows on its way to a damaging hit (rows off those
# paths, e.g. the rod visual 10802211 or the strike tail 10802215.., stay native) and the hits get private x0.7 attack rows.
# Copies are distinct IDs, so a copied rod field is never 10802212 and never makes the rod's orb timer (partners don't chain;
# the previous per-owner record in GF is gone). 7A: the copies of rows in the 7A table get 1.5x twins, listed for GF in
# native/gf-src/modules/homing/RecluseLatentPartners.gen.h (written below).
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit"))
import portkit as _pk
PARTNER_RATE = 0.7
PARTNER_CHAINS = {
    "rod": [10802201, 10802202, 10802203, 10802204, 10802205, 10802206, 10802207, 10802208, 10802209, 10802210,
            10802212, 10802213, 10802214],                       # root = 9795029 (triggered rod), hits 82201 / 82200
    "gravity": [10802001, 10802002, 10802003, 10802004, 10802005, 10802007, 10802008, 10802009],   # timer 9795042 -> 001
    "storm": [10802300, 10802301],                              # partner roots (breath -> Cold Storm), carrier 9795026
}
ENLARGED_NATIVE = {10802005, 10802007, 10802008, 10802009, 10802212, 10802213, 10802214, 10802300, 10802301}
_ids = iter(range(9795043, 9795100))
PCOPY = {src: next(_ids) for chain in PARTNER_CHAINS.values() for src in chain}
PCOPY_7A = {PCOPY[src]: next(_ids) for chain in PARTNER_CHAINS.values() for src in chain if src in ENLARGED_NATIVE}
_rd = _pk.port_read({"game": "nr", "regulation": str(BASE_REG), "defs": str(_pk.proj(_pk.CONFIG["games"]["nr"]["defs"])),
                     "params": [{"param": "Bullet", "ids": sorted(PCOPY), "fields": ["HitBulletID", "intervalCreateBulletId", "atkId_Bullet"]}]})
NATIVE_LINKS = {r["id"]: r["cells"] for r in _rd["params"]["Bullet"]["rows"]}
assert set(NATIVE_LINKS) == set(PCOPY), set(PCOPY) - set(NATIVE_LINKS)
ATK_FLATS = ("atkPhys", "atkMag", "atkFire", "atkThun", "atkDark")
_hit_atks = sorted({c["atkId_Bullet"] for c in NATIVE_LINKS.values() if c["atkId_Bullet"] < 690000000} | {82100})
_rd = _pk.port_read({"game": "nr", "regulation": str(BASE_REG), "defs": str(_pk.proj(_pk.CONFIG["games"]["nr"]["defs"])),
                     "params": [{"param": "AtkParam_Pc", "ids": _hit_atks, "fields": list(ATK_FLATS)}]})
NATIVE_ATK = {r["id"]: r["cells"] for r in _rd["params"]["AtkParam_Pc"]["rows"]}
assert set(NATIVE_ATK) == set(_hit_atks), _hit_atks
P_ATK = {aid: 9795060 + i for i, aid in enumerate(_hit_atks)}   # 82000 82010 82011 82012 82100 82200 82201 82300 82310
assert max(P_ATK.values()) < 9795070 and max(PCOPY_7A.values()) < 9795100

RING = {"numShoot": 12, "shootInterval": 0.0, "shootAngle": 0, "shootAngleInterval": 30, "isSyncBulletCulcDumypolyPos": 0}
# the breath's Type64 events (a536 45010,
# 1.43-3.73 s) have FireContinuously = 1, so the emitter fires a volley every shootInterval until the event ends
# (MultiShot.h notes); native breath = 3-way every 0.3 s. rings had shootInterval 0 = one volley. The swapped
# roots (9795030..33) now repeat every 0.3 s like the native one.
HELD_RING = {**RING, "shootInterval": 0.3}
RING_7A = {"hitRadius": 0.15, "hitRadiusMax": 3.75, "life": 1.80}   # = 9795117 / 9795118 (1.5x)
imp("Bullet", 10802100, 9795030, "[Overload] Affinity Breath Ring (12-way, held)", dict(HELD_RING))
imp("Bullet", 10802101, 9795031, "[Overload] Affinity Breath Heal Ring (12-way, held)", dict(HELD_RING))
imp("Bullet", 10802100, 9795032, "[Overload] Affinity Breath Ring 1.5x (7A, held)", {**HELD_RING, "sfxId_Bullet": 9795118, **RING_7A})
imp("Bullet", 10802101, 9795033, "[Overload] Affinity Breath Heal Ring 1.5x (7A, held)", {**HELD_RING, **RING_7A})
# the ring a Cold Storm triggers is a partner created from the storm's one-shot request, so it can't be held (a partner
# of a held request would never stop: MultiShot.h). It is a carrier instead: follows the caster for the native breath's
# 2.3 s and drops a one-shot ring volley every 0.3 s. Children are their own rows (9795038..41) so GF never mistakes them
# for a teammate's swapped ring root (OnCreate remoteRing). Donor = follow-shooter emitter 76140056, like 9795026.
RING_CARRIER = {"life": 2.3, "intervalCreateTimeMin": 0.3, "intervalCreateTimeMax": 0.3, "intervalCreateWaitTime": 0.0}
imp("Bullet", 10802100, 9795038, "[Overload] Affinity Breath Ring Volley (carrier child)", {**RING, "atkId_Bullet": P_ATK[82100]})
imp("Bullet", 10802101, 9795039, "[Overload] Affinity Breath Heal Ring Volley (carrier child)", dict(RING))
imp("Bullet", 10802100, 9795040, "[Overload] Affinity Breath Ring Volley 1.5x (7A, carrier child)", {**RING, "sfxId_Bullet": 9795118, **RING_7A,
    "atkId_Bullet": P_ATK[82100]})
imp("Bullet", 10802101, 9795041, "[Overload] Affinity Breath Heal Ring Volley 1.5x (7A, carrier child)", {**RING, **RING_7A})
imp("Bullet", 76140056, 9795034, "[Overload] Ring Breath Carrier (2.3 s, every 0.3 s)", {**RING_CARRIER, "intervalCreateBulletId": 9795038})
imp("Bullet", 76140056, 9795035, "[Overload] Ring Breath Heal Carrier (2.3 s, every 0.3 s)", {**RING_CARRIER, "intervalCreateBulletId": 9795039})
imp("Bullet", 76140056, 9795036, "[Overload] Ring Breath Carrier 1.5x (7A)", {**RING_CARRIER, "intervalCreateBulletId": 9795040})
imp("Bullet", 76140056, 9795037, "[Overload] Ring Breath Heal Carrier 1.5x (7A)", {**RING_CARRIER, "intervalCreateBulletId": 9795041})


# Gravity Orb -> Lightning Rod at the start of the cast: a535 45010 gets a frame-10 CastHighlightedMagic event (tae/build_tae.py
# CAST_PROBE) firing Magic 8020 RefId2 = inert probe 9795028. GF turns the probe into rod root 9795029 (= native 10802200,
# own ID so every game can tell a triggered rod from a cast one) only for 元素超载 owners; otherwise the probe dies unseen.
# In-place edit = clone the base row into its own ID group with the overrides, then remove the original (occurrence 0).
clone_dup("Magic", 8020, {"refId1": 10802000, "refId2": -1}, None, {"refCategory2": 1, "refId2": 9795028})
ops[-1].pop("targetRowName")
ops.append({"type": "removeRow", "targetParam": "Magic", "rowId": 8020, "occurrence": 0,
            "expectedFields": {"refId1": 10802000, "refId2": -1}})
imp("Bullet", 10802200, 9795028, "[Overload] Gravity Orb Cast-Start Probe (inert unless swapped)", {
    "atkId_Bullet": 690000001, "HitBulletID": -1, "spEffectIDForShooter": -1, "life": 0.01,
    "initVellocity": 0, "maxVellocity": 0, "minVellocity": 0, "homingAngle": 0, "isEnableAutoHoming": 0})
imp("Bullet", 10802200, 9795029, "[Overload] Lightning Rod Root (triggered by Gravity Orb)", {"HitBulletID": PCOPY[10802201]})
# Lightning Rod -> Gravity Orb just before the strike: the rod field 10802212 (life 5.4, atk Hit None) strikes on expiry
# (HitBulletID 10802213). GF adds this timer with the field; on expiry it starts the orb's landing step (copy of 10802001:
# falls under gravity 200 for 0.1 s, i.e. drops onto the ground like a native orb), then the orb pulls three times over 1 s
# and blasts 0.55 s later (10802003 0.5 + 10802004 0.05): blast at 5.30 s, strike at 5.40 s.
imp("Bullet", 10802212, 9795042, "[Overload] Rod -> Gravity Orb Timer (3.65 s)", {
    "life": 3.65, "HitBulletID": PCOPY[10802001], "sfxId_Bullet": -1, "hitRadius": 0.1})
# a native Cold Storm cast (a538 45010) fires the storm field 10802301 (1.27 s) five
# times, 1.33 s apart (Type64 slot 1 at 1.23/2.57/3.90/5.23/6.57); the partner made only one. GF now adds this carrier with
# the first field: it follows the caster and makes four more fields 1.333 s apart (first at the wait time, like native
# 205910100 / 210760000). Donor = the project's follow-shooter emitter 76140056 (atk 1, no sfx, penetrates everything).
STORM_CARRIER = {"life": 5.45, "intervalCreateTimeMin": 1.333, "intervalCreateTimeMax": 1.333, "intervalCreateWaitTime": 1.333}
imp("Bullet", 76140056, 9795026, "[Overload] Cold Storm Carrier (4 more fields, follows caster)", {
    **STORM_CARRIER, "intervalCreateBulletId": PCOPY[10802301]})
imp("Bullet", 76140056, 9795027, "[Overload] Cold Storm Carrier 1.5x (7A)", {
    **STORM_CARRIER, "intervalCreateBulletId": PCOPY_7A[PCOPY[10802301]]})
# Guard while a ring breath lasts (Core applies it when GF reports the local cast). Donor = Undertaker relic buff 7037101
# (damage cuts + toughnessDamageCutRate 0 = no poise damage); cuts 0.65 -> 0.2, no icon / glow / text.
CUT = {f: 0.2 for f in ("slashDamageCutRate", "blowDamageCutRate", "thrustDamageCutRate", "neutralDamageCutRate",
                        "magicDamageCutRate", "fireDamageCutRate", "thunderDamageCutRate", "darkDamageCutRate")}
# 2.0 -> 2.4 s, the ring now sprays for the native breath's 2.3 s.
imp("SpEffectParam", 7037101, 8973230, "[Overload] Ring Breath Guard (damage x0.2, no poise damage, 2.4s)", {
    **CUT, "toughnessDamageCutRate": 0.0, "effectEndurance": 2.4, "motionInterval": 0.0,
    "iconId": -1, "secondaryIconId": -1, "vfxId": -1, "spEffectTextId_1": -1, "spEffectTextId_2": -1,
    "spCategory": 0, "isDisableNetSync": 0,
})

# ============================================================================
# 7. 【隐士】强化混合魔法 (8972244, Plan 7A) — 25 enlarged Cocktail Bullets (9795100..9795124)
# 1.35x -> 1.5x (radius; FXRs 9795110..122 via vfx/build_cocktail_scale.mjs 1.5)
#    and the card's own x1.2 tag-122 damage (CARD_SP_EXTRA). Values = native x SCALE_7A (natives listed for the build log).
# ============================================================================
SCALE_7A = 1.5
r2 = lambda v: round(v * SCALE_7A, 3)
ENLARGED_COCKTAILS = [
    # (new_id, src_id, new_sfx_or_None, native fields to scale, name)
    (9795100, 10800001, 9795110, {"hitRadius": 2.5},                       "Pure Fire Whirlwind Impact"),
    (9795101, 10800003, 9795111, {"hitRadius": 2.0, "hitRadiusMax": 2.5},  "Pure Fire Whirlwind Tornado"),
    (9795102, 10800104, 9795112, {"hitRadius": 3.0},                       "Pure Magic Encircling Burst 1"),
    (9795103, 10800106, 9795112, {"hitRadius": 3.0},                       "Pure Magic Encircling Burst 2"),
    (9795104, 10800108, 9795112, {"hitRadius": 3.0},                       "Pure Magic Encircling Burst 3"),
    (9795105, 10801016, 9795113, {"hitRadius": 6.0, "hitRadiusMax": 6.0},  "Magic/Fire Wraith Flame Blast"),
    (9795106, 10801100, 9795114, {"hitRadius": 7.0, "hitRadiusMax": 7.0},  "Fire/Lightning Flamebolt"),
    (9795107, 10801200, 9795115, {"hitRadius": 3.0, "hitRadiusMax": 10.0}, "Fire/Holy Warm Torch Visual"),
    (9795108, 10801201, None,    {"hitRadius": 3.0, "hitRadiusMax": 10.0}, "Fire/Holy Warm Torch 1"),
    (9795109, 10801202, None,    {"hitRadius": 3.0, "hitRadiusMax": 10.0}, "Fire/Holy Warm Torch 2"),
    (9795110, 10801203, None,    {"hitRadius": 3.0, "hitRadiusMax": 10.0}, "Fire/Holy Warm Torch Regen"),
    (9795111, 10801300, 9795116, {"hitRadius": 0.2, "life": 0.6},          "Magic/Lightning Magic Blade Wave"),
    (9795112, 10801301, None,    {"hitRadius": 0.2, "life": 0.15},         "Magic/Lightning Magic Blade Edges"),
    (9795113, 10802005, 9795117, {"hitRadius": 6.0, "hitRadiusMax": 12.0}, "Gravity Orb Blast"),
    (9795114, 10802007, None,    {"hitRadius": 6.0},                       "Gravity Pull Near"),
    (9795115, 10802008, None,    {"hitRadius": 9.0},                       "Gravity Pull Med"),
    (9795116, 10802009, None,    {"hitRadius": 12.0},                      "Gravity Pull Far"),
    (9795117, 10802100, 9795118, {"hitRadius": 0.1, "hitRadiusMax": 2.5, "life": 1.2}, "Affinity Breath Damage"),
    (9795118, 10802101, None,    {"hitRadius": 0.1, "hitRadiusMax": 2.5, "life": 1.2}, "Affinity Breath Heal"),
    (9795119, 10802212, 9795119, {"hitRadius": 7.0},                       "Lightning Rod Field"),
    (9795120, 10802213, 9795120, {"hitRadius": 7.0},                       "Lightning Rod Strike FX"),
    (9795121, 10802214, None,    {"hitRadius": 7.0},                       "Lightning Rod Strike Hit"),
    (9795122, 10802300, 9795122, {"hitRadius": 0.1, "hitRadiusMax": 3.0},  "Cold Storm Initial"),
    (9795123, 10802301, 9795121, {"hitRadius": 15.0, "hitRadiusMax": 15.0}, "Cold Storm Storm"),
    (9795124, 10802302, None,    {"hitRadius": 15.0, "hitRadiusMax": 15.0}, "Cold Storm Negation Down"),
]
ENLARGED_COCKTAILS = [(nid, sid, nsfx, {k: r2(v) for k, v in nat.items()}, f"[7A {SCALE_7A}x] {nm}")
                      for nid, sid, nsfx, nat, nm in ENLARGED_COCKTAILS]
assert {k: v for k, v in ENLARGED_COCKTAILS[17][3].items()} == {"hitRadius": 0.15, "hitRadiusMax": 3.75, "life": 1.8} == RING_7A
for nid, sid, nsfx, ov, nm in ENLARGED_COCKTAILS:
    fields = dict(ov)
    if nsfx is not None:
        fields["sfxId_Bullet"] = nsfx
    imp("Bullet", sid, nid, nm, fields)

# ============================================================================
# 8. 元素超载 partner chains (see section 6): private copies, x0.7 hits, 1.5x twins for 7A
# ============================================================================
ENLARGED_BY_SRC = {sid: (nid, nsfx, ov) for nid, sid, nsfx, ov, nm in ENLARGED_COCKTAILS}
assert ENLARGED_NATIVE == {s for s in PCOPY if s in ENLARGED_BY_SRC}
for aid, pid in P_ATK.items():
    imp("AtkParam_Pc", aid, pid, f"[Overload Partner x{PARTNER_RATE}] copy of {aid}",
        {f: int(round(NATIVE_ATK[aid][f] * PARTNER_RATE)) for f in ATK_FLATS if NATIVE_ATK[aid][f]})
def _partner_links(src):
    c = NATIVE_LINKS[src]
    return {"HitBulletID": PCOPY.get(c["HitBulletID"], c["HitBulletID"]),
            "intervalCreateBulletId": PCOPY.get(c["intervalCreateBulletId"], c["intervalCreateBulletId"]),
            "atkId_Bullet": P_ATK.get(c["atkId_Bullet"], c["atkId_Bullet"])}
for kind, chain in PARTNER_CHAINS.items():
    for src in chain:
        imp("Bullet", src, PCOPY[src], f"[Overload Partner {kind}] copy of {src}", _partner_links(src))
        if PCOPY[src] in PCOPY_7A:
            _nid, _nsfx, _ov = ENLARGED_BY_SRC[src]
            imp("Bullet", src, PCOPY_7A[PCOPY[src]], f"[Overload Partner {kind} 7A {SCALE_7A}x] copy of {_nid}",
                {**_partner_links(src), **_ov, **({"sfxId_Bullet": _nsfx} if _nsfx is not None else {})})
_gen = Path(os.environ.get("RL_PARTNERS_H", TASK / "out/RecluseLatentPartners.gen.h"))
_gen.parent.mkdir(exist_ok=True, parents=True)
_pairs = ",\n".join(f"    {{{a}, {b}}}" for a, b in sorted(PCOPY_7A.items()))
_gen.write_text(f"""// Generated by reg/build_reg.py section 8 - do not edit.
// 元素超载 partner chains: private copies of the native rows on the way to every damaging hit (attack rows x{PARTNER_RATE}).
constexpr int kPartnerStormRoot = {PCOPY[10802300]}, kPartnerStormField = {PCOPY[10802301]};   // copies of 10802300 / 10802301
// copy -> its 1.5x twin (7A), sorted by copy ID
constexpr EnlargePair kPartnerEnlarge[{len(PCOPY_7A)}] = {{
{_pairs},
}};
""", encoding="utf-8")
print("PARTNER_CHAINS", {k: [PCOPY[s] for s in v] for k, v in PARTNER_CHAINS.items()}, "7A", PCOPY_7A, "ATK", P_ATK)

cfg = {
    "schemaVersion": 2,
    "conflictPolicy": "error",
    "expectedInputSha256": base_sha,
    "operations": ops,
}
cfg_path = REG_WORK / "operations.json"
cfg_path.write_text(json.dumps(cfg, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
print(f"Wrote {cfg_path} with {len(ops)} operations (base sha={base_sha[:12]})")

# Apply -> Validate -> Audit
apply_rep = REG_WORK / "apply-report.json"
val_rep = REG_WORK / "validate-report.json"
aud_rep = REG_WORK / "audit-report.json"

for label, cmd in [
    ("apply", [str(NR_REG), "apply", "--input", str(BASE_REG), "--output", str(OUT_REG),
               "--config", str(cfg_path), "--schema-dir", str(SCHEMA_DIR), "--report", str(apply_rep), "--force"]),
    ("validate", [str(NR_REG), "validate", "--input", str(OUT_REG), "--schema-dir", str(SCHEMA_DIR),
                  "--expected-member-count", "252", "--require-zero-inversions", "--report", str(val_rep)]),
    ("audit", [str(NR_REG), "audit", "--before", str(BASE_REG), "--after", str(OUT_REG),
               "--schema-dir", str(SCHEMA_DIR), "--report", str(aud_rep)]),
]:
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    print(f"nr-regulation {label}: rc={r.returncode} stdout={r.stdout.strip()[:200]} stderr={r.stderr.strip()[:400]}")
    if r.returncode != 0:
        sys.exit(r.returncode)

out_sha = hashlib.sha256(OUT_REG.read_bytes()).hexdigest()
print(f"REG_BUILD_PASS|ops={len(ops)}|out_sha={out_sha}|bytes={OUT_REG.stat().st_size}")
