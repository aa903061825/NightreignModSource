import json
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

P = Path(__file__).resolve().parents[3]
W = Path(__file__).resolve().parent
sys.path.insert(0, str(P / "tools/EldenNR-PortKit/weaponport"))
from core import PARAMDEX, load, save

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

pf = load(W / "param-rows-final.json")
rows = pf["rows"] if isinstance(pf, dict) else pf

tables = sorted({r["table"] for r in rows})
rename_maps = {}
cli_col_sets = {}
for t in tables:
    cli_f = parse_def_fields(CLI_DEFS, t)
    wb_f = parse_def_fields(WB_DEFS, t)
    cli_col_sets[t] = set(cli_f)
    if len(cli_f) == len(wb_f):
        rmap = {w: c for w, c in zip(wb_f, cli_f) if w != c}
    else:
        rmap = {}
        print(f"WARNING: field count differs for {t}: cli={len(cli_f)}, wb={len(wb_f)}")
    if rmap:
        print(f"{t} CLI vs WitchyBND renames ({len(rmap)}):", list(rmap.items())[:15])
    rename_maps[t] = rmap

remapped = []
dropped = []
for r in rows:
    t = r["table"]
    rmap = rename_maps[t]
    valid = cli_col_sets[t]
    if "fields" in r:
        new_fields = []
        seen = set()
        for f in r["fields"]:
            fn = f["field"]
            if fn not in valid and fn in rmap:
                remapped.append((t, r["rowId"], fn, rmap[fn], f["after"]))
                fn = rmap[fn]
            if fn not in valid:
                dropped.append((t, r["rowId"], fn, f["after"]))
                continue
            new_fields.append(dict(f, field=fn))
            seen.add(fn)
        # Ensure Magic rows explicitly keep enableSparringGrounds = 1 (owner_param.ps1 resets it to 0 unless explicit!)
        if t == "Magic" and "enableSparringGrounds" in valid and "enableSparringGrounds" not in seen:
            new_fields.append({"field": "enableSparringGrounds", "after": 1})
        r["fields"] = new_fields
    if "afterFields" in r and r["afterFields"]:
        new_af = {}
        for k, v in r["afterFields"].items():
            kn = rmap.get(k, k) if k not in valid else k
            if kn not in valid:
                dropped.append((t, r["rowId"], k, v))
                continue
            new_af[kn] = v
        r["afterFields"] = new_af

print("Remapped fields:", remapped)
print("Dropped unknown fields:", dropped)
save(W / "param-rows-final.json", rows)
print("Updated param-rows-final.json cleanly!")
