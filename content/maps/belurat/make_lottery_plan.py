# Builds the Belurat lottery import plan against our current regulation exports.
# Inputs: analysis/regulation-audit-vs-vanilla.json (Belurat vs vanilla, full fields of added/modified rows),
#         analysis/params/ours-*.json (our rows with fields), the MMV small-base CSV (argv[1]).
# Outputs in plan/: pattern-map.json, ops-lottery.json (nr-regulation apply v1), cells-worldmap.json (PatchParamCells
#         patches only), smallbase-append.csv (rows to append, no header), plan-summary.json.
import csv, json, os, sys
from collections import defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
WD = os.path.dirname(HERE)
os.chdir(WD)
from pathlib import Path
Path('plan').mkdir(exist_ok=True)
BASE_CSV = sys.argv[1]
SRC_REG = "../src/Belurat_Tower_Settlement_v0.1.13_prerelease/regulation.bin"  # relative to plan/

audit = json.load(open("analysis/regulation-audit-vs-vanilla.json", encoding="utf-8"))
def table(name):
    for p in audit["paramDifferences"]:
        if p["memberName"].replace("\\", "/").split("/")[-1] == name + ".param":
            return p["rows"]
    raise KeyError(name)
def fields(r): return {f["field"]: f["after"] for f in r["fields"]}
def ours(name): return json.load(open(f"analysis/params/ours-{name}.json", encoding="utf-8"))["rows"]

BEL_PATTERNS = list(range(320, 360)) + list(range(1200, 1210))
NEW_FIRST = 5200

# --- our free ranges
o_pa = ours("LotResultPlayAreaParam"); o_fl = ours("LotResultMapPatternFlag"); o_mps = ours("MapPatternSet")
o_lb = ours("LotBaseMapPatternFlag"); o_wm = ours("WorldMapPointParam")
max_pattern = max(r["fields"]["patternId"] for r in o_fl)
assert max(r["id"] for r in o_pa) == max_pattern == NEW_FIRST - 1, (max(r["id"] for r in o_pa), max_pattern)
flag_first = max(r["id"] for r in o_fl) + 1
csv_rows = []
with open(BASE_CSV, encoding="ascii", newline="") as f:
    rd = csv.reader(f); header = next(rd)
    for row in rd:
        if row: csv_rows.append(row)
csv_first = max(int(r[0]) for r in csv_rows) + 1
assert max(int(r[3]) for r in csv_rows) == NEW_FIRST - 1
pmap = {old: NEW_FIRST + i for i, old in enumerate(BEL_PATTERNS)}

lord = {}
for r in o_mps:
    if r["id"] % 10 == 0 and r["name"].startswith("["): lord[r["id"] // 10] = r["name"].split("]")[0] + "]"

ops, summary = [], defaultdict(int)
def imp(param, src, dst, name, overrides=None, insertion="sorted-by-id"):
    ops.append({"type": "importRow", "targetParam": param, "sourceRegulation": SRC_REG, "sourceParam": param,
                "sourceRowId": src, "targetRowId": dst, "targetRowName": name, "insertion": insertion,
                "fieldOverrides": overrides or {}})
    summary[param] += 1

# MapPatternSet: Belurat sets keep their ids (6..76, 1086, 1096), weight 0.
o_mps_ids = {r["id"] for r in o_mps}
for r in table("MapPatternSet"):
    assert r["change"] == "added" and r["rowId"] not in o_mps_ids
    f = fields(r); assert f["weight"] == 0 and f.get("chaosMatchWeight", 0) == 0, r["rowId"]
    imp("MapPatternSet", r["rowId"], r["rowId"], f"{lord.get(r['rowId'] // 10, '')} Shifting Earth: Belurat".strip())

o_lb_ids = {r["id"] for r in o_lb}
for r in table("LotBaseMapPatternFlag"):
    assert r["change"] == "added" and r["rowId"] not in o_lb_ids
    imp("LotBaseMapPatternFlag", r["rowId"], r["rowId"], "[Belurat]")

# PlayArea: id == patternId.
pa = {r["rowId"]: r for r in table("LotResultPlayAreaParam")}
assert sorted(pa) == BEL_PATTERNS
for old in BEL_PATTERNS:
    assert fields(pa[old])["patternId"] == old
    imp("LotResultPlayAreaParam", old, pmap[old], "[Belurat]", {"patternId": pmap[old]}, "append")

# MapPatternFlag: keep (patternId, row id) order, append after our last row.
fl = [r for r in table("LotResultMapPatternFlag")]
assert all(r["change"] == "added" for r in fl) and all(fields(r)["patternId"] in pmap for r in fl)
fl.sort(key=lambda r: (pmap[fields(r)["patternId"]], r["rowId"]))
set_of = {}
for i, r in enumerate(fl):
    f = fields(r); set_of.setdefault(f["patternId"], f["patternSetId"])
    imp("LotResultMapPatternFlag", r["rowId"], flag_first + i, "[Belurat]", {"patternId": pmap[f["patternId"]]}, "append")

# Small markers and menu rows that keep their ids.
for param in ("RareMapInfoMenuParam", "MapGdRegionDrawParam"):
    for r in table(param):
        assert r["change"] == "added"
        imp(param, r["rowId"], r["rowId"], "[Belurat]")

# WorldMapPointParam: added rows keep ids; modified rows only gain eventFlagId5 = 7606 (hidden while Belurat runs).
o_wm_by = {r["id"]: r for r in o_wm}
cells = []
for r in table("WorldMapPointParam"):
    if r["change"] == "added":
        assert r["rowId"] not in o_wm_by
        imp("WorldMapPointParam", r["rowId"], r["rowId"], "[Belurat]")
    else:
        assert [x["field"] for x in r["fields"]] == ["eventFlagId5"], r["rowId"]
        x = r["fields"][0]; cur = o_wm_by[r["rowId"]]["fields"]["eventFlagId5"]
        # 43 rows 0 -> 7606; 14 rows swap a native hide flag for one of the author's 12005xxx flags (their EMEVD sets it).
        assert cur == x["before"] and (x["after"] == 7606 or 12005000 <= x["after"] < 12006000), (r["rowId"], cur, x)
        cells.append({"param": "WorldMapPointParam", "rowId": r["rowId"], "field": "eventFlagId5", "expected": cur, "value": x["after"]})

# Small bases -> CSV rows appended after ours, ordered by new pattern id.
sb = [r for r in table("LotResultSmallBaseAndSpot")]
assert all(r["change"] == "added" for r in sb) and all(fields(r)["patternId"] in pmap for r in sb)
sb.sort(key=lambda r: (pmap[fields(r)["patternId"]], r["rowId"]))
cols = header[2:-1] if header[-1] == "" else header[2:]
assert cols == ["unknown_0", "patternId", "attachId", "smallBaseMapId", "mapIndex", "variationId", "unknown_0x12", "modifier"], cols
os.makedirs("plan", exist_ok=True)
with open("plan/smallbase-append.csv", "w", encoding="ascii", newline="") as out:
    for i, r in enumerate(sb):
        f = dict(fields(r)); f["patternId"] = pmap[f["patternId"]]
        out.write(",".join([str(csv_first + i), ""] + [str(f[c]) for c in cols]) + ",\r\n")

json.dump({"belurat": BEL_PATTERNS, "new": [pmap[p] for p in BEL_PATTERNS],
           "patternSet": {str(pmap[p]): set_of[p] for p in BEL_PATTERNS}}, open("plan/pattern-map.json", "w"), indent=1)
json.dump({"schemaVersion": 1, "conflictPolicy": "error", "operations": ops}, open("plan/ops-lottery.json", "w"), indent=1)
json.dump({"patches": cells}, open("plan/cells-worldmap.json", "w"), indent=1)
res = {"patterns": f"{BEL_PATTERNS[0]}-{BEL_PATTERNS[-1]} -> {NEW_FIRST}-{NEW_FIRST + len(BEL_PATTERNS) - 1}",
       "mapPatternFlagRows": f"{flag_first}-{flag_first + len(fl) - 1}", "csvRows": f"{csv_first}-{csv_first + len(sb) - 1}",
       "importOps": dict(summary), "worldMapCells": len(cells)}
json.dump(res, open("plan/plan-summary.json", "w"), indent=1, ensure_ascii=False)
print(json.dumps(res, ensure_ascii=False))
