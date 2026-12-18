import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

P = Path(__file__).resolve().parents[3]
W = Path(__file__).resolve().parent
sys.path.insert(0, str(P / "tools/EldenNR-PortKit"))
sys.path.insert(0, str(P / "tools/EldenNR-PortKit/weaponport"))

import portkit as pk
from core import PARAMDEX, Batch, load, save

from local_batch import LocalBatch
b = LocalBatch(W)
base_reg = pk.Regulation("nr", b.effective("regulation.bin"))

CLI_DEFS = P / "tools/Nightreign-Regulation-CLI/dist/win-x64/schemas/NR/Defs"
WB_DEFS = PARAMDEX / "NR/Defs"

def parse_def_fields(root_dir, table):
    cands = [table, re.sub(r"_(PC|Pc|NPC|Npc|enemy|map)$", "", table)]
    for c in cands:
        xf = root_dir / f"{c}.xml"
        if xf.exists():
            root = ET.fromstring(xf.read_text("utf-8-sig"))
            out = []
            for f in root.findall(".//Field"):
                toks = f.attrib["Def"].split()
                nm = toks[1].split("[")[0].split(":")[0]
                out.append(nm)
            return out
    raise FileNotFoundError(f"No XML for {table} in {root_dir}")

wb_to_cli = {}
cli_cols = {}
for t in ("Magic", "Bullet", "SpEffectParam", "AtkParam_Pc"):
    cf = parse_def_fields(CLI_DEFS, t)
    wf = parse_def_fields(WB_DEFS, t)
    cli_cols[t] = set(cf)
    wb_to_cli[t] = {w: c for w, c in zip(wf, cf) if w != c} if len(cf) == len(wf) else {}
    cli_to_wb_t = {c: w for w, c in wb_to_cli[t].items()}

# Specification of all 18 approved existing spell/incantation modifications
PATCH_SPEC = [
    # 1. 引魂圣火 (Kindling Spirit, Magic:7440)
    ("Magic", 7440, {
        "mp": 15,
        "stamina": 20,
    }),
    ("SpEffectParam", 99016012, {
        "effectEndurance": 3.5,
        "maxHpRate": 1.15,
        "bCurrHPIndependeMaxHP": 1,
        "hpRecoverRate": 1.2,
        "changeHpEstusFlaskCorrectRate": 1.2,
        "motionInterval": 0.5,
        "changeHpPoint": -6,
        "changeHpRate": -0.25,
        "bAdjustFaithAblity": 0,
    }),
    ("AtkParam_Pc", 99015001, {
        "atkDark": 120,
        "atkSuperArmor": 3.0,
    }),
    ("Bullet", 99014010, {
        "hitRadius": 5.0,
    }),
    ("Bullet", 99014011, {
        "hitRadius": 5.0,
    }),

    # 2. 青蓝之海 (Cerulean Sea, Magic:4240)
    ("Magic", 4240, {
        "mp": 20,
    }),
    ("Bullet", 9784002, {
        "spEffectId1": 9786009,
        "isEndlessHit": 0,
        "dmgHitRecordLifeTime": 0.45,
    }),
    ("SpEffectParam", 9786009, {
        "invocationConditionsStateChange1": 0,
        "isWaitModeDelete": 0,
        "effectTargetFriendlyTarget": 1,
        "effectTargetSelfTarget": 1,
        "effectTargetOpposeTarget": 0,
        "motionInterval": 0.25,
        "changeMpPoint": -1,
        "changeMpRate": -0.2,
    }),
    ("SpEffectParam", 9786008, {
        "effectTargetSelf": 0,
        "effectTargetFriend": 0,
        "effectTargetFriendlyTarget": 0,
        "effectTargetSelfTarget": 0,
        "effectTargetEnemy": 1,
        "effectTargetOpposeTarget": 1,
        "magicDamageCutRate": 1.15,
        "fireDamageCutRate": 1.15,
        "thunderDamageCutRate": 1.15,
        "darkDamageCutRate": 1.15,
    }),

    # 3. 艾奥尼亚的祝福 (Blessed Aeonia, Magic:7444)
    ("Magic", 7444, {
        "mp": 14,
        "stamina": 18,
    }),
    ("SpEffectParam", 99016020, {
        "changePoisonResistPoint": 150,
        "changeDiseaseResistPoint": 150,
        "poisonDefDamageRate": 0.7,
        "diseaseDefDamageRate": 0.7,
    }),

    # 4. 远方之恢复 (Heal from Afar, Magic:7487)
    ("Magic", 7487, {
        "mp": 42,
        "stamina": 40,
    }),
    ("SpEffectParam", 99306222, {
        "changeHpPoint": -420,
    }),
    ("SpEffectParam", 99306223, {
        "changeHpPoint": -550,
    }),

    # 5. 芙柔桑克斯的龙雷 (Dragonbolt of Florissax, Magic:7477)
    ("Magic", 7477, {
        "mp": 26,
        "stamina": 30,
    }),
    ("SpEffectParam", 99306098, {
        "defEnemyDmgCorrectRate_Physics": 0.85,
        "defEnemyDmgCorrectRate_Magic": 0.85,
        "defEnemyDmgCorrectRate_Fire": 0.85,
        "defEnemyDmgCorrectRate_Thunder": 0.85,
        "defEnemyDmgCorrectRate_Dark": 0.85,
        "poisonDefDamageRate": 0.85,
        "diseaseDefDamageRate": 0.85,
        "bloodDefDamageRate": 0.85,
        "curseDefDamageRate": 0.85,
        "freezeDefDamageRate": 0.85,
        "sleepDefDamageRate": 0.85,
        "madnessDefDamageRate": 0.85,
    }),

    # 6. 月寒 (Moonchill, Magic:4481)
    ("Magic", 4481, {
        "mp": 18,
        "stamina": 22,
    }),
    ("SpEffectParam", 99732015, {
        "defEnemyDmgCorrectRate_Physics": 0.85,
        "defEnemyDmgCorrectRate_Magic": 0.85,
        "defEnemyDmgCorrectRate_Fire": 0.85,
        "defEnemyDmgCorrectRate_Thunder": 0.85,
        "defEnemyDmgCorrectRate_Dark": 0.85,
    }),

    # 7. 守护小宇宙 (Warding Microcosm, Magic:5340)
    ("Magic", 5340, {
        "mp": 24,
        "stamina": 25,
    }),

    # 8. 腐败武器 (Rotten Armament, Magic:7461)
    ("Magic", 7461, {
        "mp": 18,
        "stamina": 12,
    }),
    ("SpEffectParam", 99206004, {
        "effectEndurance": 75,
        "physicsAttackPower": 25,
        "physicsAttackPowerRate": 1.02,
        "bAdjustFaithAblity": 1,
        "isUseAtkParamAtkPowerCorrect": 1,
        "isExtendSpEffectLife": 1,
        "eraseOnBonfireRecover": 1,
    }),

    # 9. 癫火武器 (Frenzyflame Armament, Magic:7445)
    ("Magic", 7445, {
        "mp": 16,
        "stamina": 12,
    }),
    ("SpEffectParam", 99016023, {
        "fireAttackPower": 32,
        "fireAttackPowerRate": 1.025,
    }),

    # 10. 誓约之刃 (Pledged Blade, Magic:7441)
    ("Magic", 7441, {
        "mp": 20,
        "stamina": 12,
    }),
    ("SpEffectParam", 99016013, {
        "effectEndurance": 90,
    }),
    ("SpEffectParam", 99016014, {
        "effectEndurance": 90,
    }),
    ("SpEffectParam", 99016016, {
        "changeHpPoint": -14,
        "changeHpRate": -0.4,
    }),

    # 11. 熔融武器 (Molten Armament, Magic:12010005)
    ("Magic", 12010005, {
        "mp": 22,
        "stamina": 15,
    }),

    # 12. 虚幻小宇宙 (Fleeting Microcosm, Magic:5310 — 3-orb damage buff)
    ("AtkParam_Pc", 210741000, {
        "atkMag": 160,
        "atkSuperArmor": 10.0,
    }),
    ("AtkParam_Pc", 210741001, {
        "atkMag": 420,
        "atkSuperArmor": 16.0,
    }),
    ("AtkParam_Pc", 210741050, {
        "atkMag": 210,
        "atkSuperArmor": 12.0,
    }),
    ("AtkParam_Pc", 210741051, {
        "atkMag": 500,
        "atkSuperArmor": 20.0,
    }),

    # 13. 蚀日 (Solar Eclipse, Magic:5730)
    ("Magic", 5730, {
        "mp": 48,
        "stamina": 45,
    }),

    # 14. 莫里恩的亡焱 (Morion's Doom, Magic:7442)
    ("Magic", 7442, {
        "mp": 38,
        "stamina": 40,
        "stamina_charge": 20,
    }),

    # 15. 贝勒的残虐 (Bayle's Tyranny, Magic:7503)
    ("Magic", 7503, {
        "mp": 42,
        "stamina": 48,
    }),

    # 16. 守护灵 (Watchful Spirit, Magic:7478 — 10m/s max speed + 1.5s interval)
    ("Magic", 7478, {
        "mp": 15,
        "stamina": 20,
    }),
    ("Bullet", 99304022, {
        "intervalCreateTimeMin": 1.5,
        "intervalCreateTimeMax": 1.5,
    }),
    ("Bullet", 99304023, {
        "initVellocity": 5.0,
        "accelInRange": 3.0,
        "accelOutRange": 3.0,
        "maxVellocity": 10.0,
        "minVellocity": 5.0,
    }),

    # 17. 远方寒星 (Distant Stars, Magic:4051)
    ("Magic", 4051, {
        "mp": 24,
        "mp_charge": 24,
        "stamina": 28,
        "stamina_charge": 28,
    }),

    # 18. 融泥块 (Mass of Putrescence, Magic:5410)
    ("Magic", 5410, {
        "mp": 28,
        "mp_charge": 28,
        "stamina": 34,
        "stamina_charge": 34,
    }),
]

# Fetch all target rows from base_reg
fetch_map = {}
for tbl, rid, _ in PATCH_SPEC:
    fetch_map.setdefault(tbl, set()).add(rid)
base_reg.fetch(fetch_map)

out_rows = []
total_fields = 0
for tbl, rid, updates in PATCH_SPEC:
    r = base_reg.get(tbl, rid)
    if r is None:
        raise SystemExit(f"Missing base row {tbl}:{rid} in {b.effective('regulation.bin')}")
    cells = r["cells"]
    rmap = wb_to_cli[tbl]
    cli_to_wb = {v: k for k, v in rmap.items()}
    valid = cli_cols[tbl]
    f_list = []
    for raw_field, after_val in updates.items():
        cli_field = rmap.get(raw_field, raw_field) if raw_field not in valid else raw_field
        if cli_field not in valid:
            raise SystemExit(f"Unknown CLI field {tbl}.{raw_field} (cli={cli_field})")
        # Look up before value in pk.Regulation (which uses PARAMDEX WB_DEFS)
        wb_field = raw_field if raw_field in cells else cli_to_wb.get(cli_field, cli_field)
        if wb_field not in cells:
            raise SystemExit(f"Field {wb_field} not found in WB cells of {tbl}:{rid}")
        before_val = cells[wb_field]
        if before_val == after_val:
            continue
        f_list.append({
            "field": cli_field,
            "before": before_val,
            "after": after_val,
        })
        total_fields += 1
    if f_list:
        out_rows.append({
            "table": tbl,
            "rowId": rid,
            "operation": "modified",
            "occurrence": 0,
            "fields": f_list,
        })

save(W / "balance-param-rows.json", out_rows)
print(f"Wrote {len(out_rows)} modified rows ({total_fields} field patches) to {W / 'balance-param-rows.json'}")
for r in out_rows:
    summary = ", ".join(f"{f['field']}:{f['before']}->{f['after']}" for f in r["fields"])
    print(f"  {r['table']}:{r['rowId']} -> {summary}")
