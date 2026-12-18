import json
import subprocess
import sys
from pathlib import Path

P = Path(__file__).resolve().parents[3]
W = Path(__file__).resolve().parent
sys.path.insert(0, str(P / "tools/EldenNR-PortKit"))
sys.path.insert(0, str(P / "tools/EldenNR-PortKit/weaponport"))
import portkit as pk
from core import Batch, BINDER
from sources import source_file

from local_batch import LocalBatch
b = LocalBatch(W)
from core import ER, ERR
R_NR = str(b.effective('regulation.bin'))
R_ER = str(ER / 'regulation.bin')
R_ERR = str(ERR / 'regulation.bin')

closure = json.loads((W / "closure.json").read_text("utf-8"))
print(f"Closure rows: {len(closure['rows'])}, edges: {len(closure['edges'])}")
by_param = {}
for r in closure["rows"]:
    by_param.setdefault(r["param"], []).append(r)

for p, rr in sorted(by_param.items()):
    statuses = {}
    for r in rr:
        statuses[r["status"]] = statuses.get(r["status"], 0) + 1
    print(f"  {p}: {len(rr)} rows -> {statuses}")

# Check ER vanilla equivalents for ALL rows in closure + SOTE equivalents
er = pk.Regulation("er", R_ER)
err = pk.Regulation("er", R_ERR)
nr = pk.Regulation("nr", R_NR)

want_er = {}
for r in closure["rows"]:
    want_er.setdefault(r["param"], set()).add(r["id"])
# Also add ER SOTE Magic IDs we found: 2004710, 2004300, 2006670, 6441
want_er.setdefault("Magic", set()).update({2004710, 2004300, 2006670, 6441})
er.fetch(want_er)

# Also run portkit closure on ER vanilla for 2004710, 2004300, 2006670, 6441 so we see exact ER vanilla closures!
er_closure_path = W / "er-vanilla-closure.json"
if not er_closure_path.exists():
    subprocess.run([
        "py", "-3", "-X", "utf8", str(P / "tools/EldenNR-PortKit/portkit.py"), "closure",
        "--root", "Magic:2004710", "--root", "Magic:2004300", "--root", "Magic:2006670", "--root", "Magic:6441",
        "--depth", "16",
        "--game", "er", "--regulation", R_ER,
        "--target-game", "nr", "--target-regulation", R_NR,
        "--out", str(er_closure_path),
    ], check=True)
er_closure = json.loads(er_closure_path.read_text("utf-8"))
print(f"\nER vanilla closure (4 vanilla/SOTE spells): {len(er_closure['rows'])} rows")
for r in er_closure["rows"]:
    print(f"  ER {r['param']}:{r['id']} status={r['status']}")

# Print detailed ERR closure rows (excluding 1929xxx perfect timing chain, summarize those separately)
pt_rows = [r for r in closure["rows"] if r["param"] == "SpEffectParam" and 1929000 <= r["id"] <= 1929999]
other_rows = [r for r in closure["rows"] if not (r["param"] == "SpEffectParam" and 1929000 <= r["id"] <= 1929999)]
print(f"\nERR 1929xxx (perfect timing) SpEffect rows: {len(pt_rows)}")
print(f"ERR non-1929xxx closure rows: {len(other_rows)}")
for r in other_rows:
    er_has = er.get(r["param"], r["id"]) is not None
    print(f"  ERR {r['param']}:{r['id']} status={r['status']} depth={r['depth']} er_has={er_has}")

# Extract the 6 TAE groups from ERR and NR base
SRC_GROUPS = {
    4723: 520,  # Gravitational Missile
    5060: 411,  # Eclipsed Blade
    4640: 413,  # Silver Attunement
    4320: 527,  # Miriam's Vanishing
    6432: 528,  # Minor Erdtree
    6441: 434,  # Lord's Aid
}

tae_names = [f"a{g:03d}.tae" for g in sorted(set(SRC_GROUPS.values()))]
err_anibnd = source_file("chr/c0000.anibnd.dcx")
nr_anibnd = b.effective("chr/c0000.anibnd.dcx")
print("\nERR anibnd:", err_anibnd)
print("NR anibnd:", nr_anibnd)

for side, bnd in [("source", err_anibnd), ("base", nr_anibnd)]:
    out_dir = W / f"{side}-tae"
    out_rep = W / f"{side}-tae-extract.json"
    if not out_rep.exists():
        subprocess.run([str(BINDER), "extractmembers", str(bnd), str(out_dir), str(out_rep), *tae_names], check=False)
    ext = json.loads(out_rep.read_text("utf-8-sig"))
    print(f"{side} extracted TAEs:", [x["Name"] for x in ext.get("Extracted", [])], "Missing:", ext.get("Missing", []))

# Dump each extracted TAE with TaeEventDump
tae_dump_exe = P / "tools/TaeEventDump/bin/Release/net8.0/TaeEventDump.exe"
if not tae_dump_exe.exists():
    # find TaeEventDump
    cands = list((P / "tools").rglob("TaeEventDump.exe")) + list((P / "tools").rglob("TaeEventDump.dll"))
    print("TaeEventDump candidates:", cands)
else:
    print("TaeEventDump:", tae_dump_exe)
