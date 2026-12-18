import subprocess
import sys
from pathlib import Path

P = Path(__file__).resolve().parents[3]
W = Path(__file__).resolve().parent
sys.path.insert(0, str(P / "tools/EldenNR-PortKit"))
sys.path.insert(0, str(P / "tools/EldenNR-PortKit/weaponport"))
import portkit as pk
from core import ER, Batch, load, save

from local_batch import LocalBatch
b = LocalBatch(W)
er_reg = pk.Regulation("er", ER / "regulation.bin")
nr_reg = pk.Regulation("nr", b.effective("regulation.bin"))

er_grav_bids = list(range(210471000, 210471008)) + list(range(210471050, 210471061))
er_reg.fetch({"Bullet": set(er_grav_bids)})
nr_reg.fetch({
    "Magic": {4300, 4460, 4600, 4720, 6430},
    "Bullet": {10472000},
    "AtkParam_Pc": {47200},
    "SpEffectParam": {1643000},
})

idmap = load(W / "idmap.json")
bmap = {int(k): int(v) for k, v in idmap["params"]["Bullet"].items()}
dst_to_src_grav = {bmap[src]: src for src in er_grav_bids}

pf = load(W / "param-rows-final.json")
rows = pf["rows"] if isinstance(pf, dict) else pf

def upsert_fields(row, updates):
    donor_row = nr_reg.get(row["table"], row["donorRowId"])
    dc = donor_row["cells"] if donor_row else {}
    fmap = {f["field"]: f["after"] for f in row["fields"]}
    for k, v in updates.items():
        fmap[k] = v
    new_fields = []
    for k, v in fmap.items():
        if k == "enableSparringGrounds" or k not in dc or dc[k] != v:
            new_fields.append({"field": k, "after": v})
    row["fields"] = new_fields

# 1. Magic costs + cost-overrides.json
NEW_COSTS = {
    12310000: {"mp": 26, "stamina": 29, "mp_charge": 32, "stamina_charge": 38},  # 引力球
    12310001: {"mp": 20, "stamina": 15, "mp_charge": 0,  "stamina_charge": 0},   # 日蚀剑刃
    12310002: {"mp": 18, "stamina": 24, "mp_charge": 0,  "stamina_charge": 0},   # 银色调和
    12310003: {"mp": 8,  "stamina": 10, "mp_charge": 0,  "stamina_charge": 0},   # 米丽安的消失
    12310004: {"mp": 26, "stamina": 25, "mp_charge": 0,  "stamina_charge": 0},   # 小黄金树
    12310005: {"mp": 9,  "stamina": 10, "mp_charge": 0,  "stamina_charge": 0},   # 王之疗愈
}

cost_overrides = {}
for mid, cdict in NEW_COSTS.items():
    cost_overrides[f"Magic:{mid}"] = {k: v for k, v in cdict.items() if v > 0 or k in ("mp", "stamina")}
save(W / "cost-overrides.json", cost_overrides)

ER_TRAJECTORY_KEYS = (
    "FollowType",
    "gravityInRange",
    "gravityOutRange",
    "shootAngleXZ",
    "hormingStopRange",
    "homingBeginDist",
    "lockShootLimitAng",
    "isInheritSpeedToChild",
    "initVellocity",
    "maxVellocity",
    "minVellocity",
    "accelOutRange",
    "isPenetrateMap",
)

for r in rows:
    t, rid = r["table"], r["rowId"]
    if t == "Magic" and rid in NEW_COSTS:
        upsert_fields(r, NEW_COSTS[rid])
    elif t == "Bullet" and rid in dst_to_src_grav:
        src_bid = dst_to_src_grav[rid]
        ec = er_reg.get("Bullet", src_bid)["cells"]
        upsert_fields(r, {k: ec[k] for k in ER_TRAJECTORY_KEYS if k in ec})
    elif t == "AtkParam_Pc" and rid in (12340001, 12340002, 12340004, 12340005):
        upsert_fields(r, {"spAttribute": 10})
    elif t == "SpEffectParam" and rid == 12320003:
        upsert_fields(r, {
            "poisonDefDamageRate": 0.85,
            "diseaseDefDamageRate": 0.85,
            "bloodDefDamageRate": 0.85,
            "curseDefDamageRate": 0.85,
            "freezeDefDamageRate": 0.85,
            "sleepDefDamageRate": 0.85,
            "madnessDefDamageRate": 0.85,
        })
    elif t == "SpEffectParam" and rid == 12320011:
        upsert_fields(r, {
            "poisonInflictRate": 1.15,
            "diseaseInflictRate": 1.15,
            "bloodInflictRate": 1.15,
            "frostInflictRate": 1.15,
            "sleepInflictRate": 1.15,
            "madnessInflictRate": 1.15,
            "curseInflictRate": 1.15,
        })
    elif t == "SpEffectParam" and rid == 12320005:
        upsert_fields(r, {
            "changeHpPoint": -10,
            "changeHpRate": -0.25,
        })
    elif t == "SpEffectParam" and rid in (12320006, 12320007):
        upsert_fields(r, {
            "changePoisonResistPoint": 150,
            "changeDiseaseResistPoint": 150,
            "changeBloodResistPoint": 150,
            "changeFreezeResistPoint": 150,
            "changeSleepResistPoint": 150,
            "changeMadnessResistPoint": 150,
        })

save(W / "param-rows-final.json", rows)
subprocess.run([sys.executable, "-X", "utf8", str(W / "scripts/fix_param_rows.py")], check=True)
print("v2 params and cost-overrides updated and validated against NR CLI Defs!")
