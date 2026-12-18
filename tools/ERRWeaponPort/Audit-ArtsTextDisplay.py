#!/usr/bin/env python3
"""Audit individual arts FMG layers without equating static coverage with UI success."""
import argparse
import hashlib
import json
import sys
import unicodedata
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/EldenNR-PortKit"))
import portkit as pk

KINDS = ("ArtsName", "ArtsInfo", "ArtsCaption")


def hud_lookup(layers, art_id):
    # NR 9545e873: EA27E0 -> E5AB90 passes the arts object ID directly.
    # E5AB90 tries member 406, then 42. SwordArtsParam.textId is not consulted.
    for member in (406, 42):
        candidates = [entry for layer in layers if layer["memberId"] == member
                      for entry in layer["rawEntries"] if entry["id"] == art_id]
        if len(candidates) > 1:
            return {"status": "AMBIGUOUS", "artId": art_id, "memberId": member}
        if candidates and candidates[0]["text"] is not None:
            return {"status": "TEXT", "artId": art_id, "memberId": member,
                    "text": candidates[0]["text"]}
    return {"status": "MISSING", "artId": art_id, "text": "?ArtsName?"}


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--snapshot", required=True, type=Path)
    parser.add_argument("--audit", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    snap, audit = pk.load_json(args.snapshot), pk.load_json(args.audit)
    if snap["identity"] != audit["identity"]:
        raise RuntimeError("Snapshot and weapon audit identities differ")
    for item in [snap["identity"]["regulation"], *snap["identity"]["text"]]:
        if sha(item["path"]) != item["sha256"]:
            raise RuntimeError("Snapshot input changed: " + item["path"])
    requests = []
    for item in snap["identity"]["text"]:
        for suffix in ("", "_dlc01", "_dlc02"):
            for kind in KINDS:
                requests.append({"bnd": item["path"], "fmg": kind + suffix,
                                 "ids": "*", "raw": True})
    raw = pk.port_read({"fmg": requests})
    layers = [layer for layer in raw["fmg"] if "rawEntries" in layer]
    if any("rawEntries" not in layer for layer in raw["fmg"] if "error" not in layer):
        raise RuntimeError("PortRead lacks raw FMG support; rebuild the maintained reader")
    structures, anomalies = [], []
    for layer in layers:
        counts = Counter(e["id"] for e in layer["rawEntries"])
        structures.append({"bnd": layer["bnd"], "fmg": layer["fmg"],
                           "memberId": layer["memberId"], "unicode": layer["unicode"],
                           "duplicateIds": {i: n for i, n in counts.items() if n > 1},
                           "emptyEntries": [e for e in layer["rawEntries"] if not e["text"]],
                           "strictlyAscendingIds": all(a["id"] < b["id"] for a, b in zip(layer["rawEntries"], layer["rawEntries"][1:]))})
        for entry in layer["rawEntries"]:
            text = entry["text"] or ""
            chars = [{"index": i, "codepoint": f"U+{ord(c):04X}"}
                     for i, c in enumerate(text)
                     if c == "\ufffd" or (unicodedata.category(c) in ("Cc", "Cs", "Co", "Cn")
                                          and c not in "\n\r\t")]
            if chars:
                anomalies.append({"fmg": layer["fmg"], **entry, "characters": chars})
    arts = {r["id"]: r for r in snap["data"]["params"]["SwordArtsParam"]["rows"]}
    used = {a["id"]: a for a in audit["arts"]}
    inventory, missing_short, layer_gaps, hud_missing, hud_conflicts = [], [], [], [], []
    for aid, art in sorted(arts.items()):
        tid = art["cells"].get("textId", aid)
        item = {"artId": aid, "textId": tid, "referencedByAuditedWeapons": aid in used,
                "name": used.get(aid, {}).get("name"), "layers": [], "directIdLayers": [],
                "hudName": hud_lookup(layers, aid)}
        for layer in layers:
            base = layer["fmg"].split("_dlc")[0]
            item["layers"].append({"fmg": layer["fmg"], "bnd": layer["bnd"],
                                   "memberId": layer["memberId"], "kind": base,
                                   "entries": [e for e in layer["rawEntries"] if e["id"] == tid]})
            if aid != tid:
                item["directIdLayers"].append({"fmg": layer["fmg"], "bnd": layer["bnd"],
                                               "entries": [e for e in layer["rawEntries"] if e["id"] == aid]})
        if aid in used:
            hud = item["hudName"]
            if hud["status"] != "TEXT" or not hud.get("text"):
                hud_missing.append({**hud, "weaponIds": used[aid]["weaponIds"]})
            elif hud["text"] != item["name"]:
                hud_conflicts.append({**hud, "mappedName": item["name"], "textId": tid,
                                      "weaponIds": used[aid]["weaponIds"]})
            if not any(e["text"] for l in item["layers"] if l["kind"] == "ArtsInfo" for e in l["entries"]):
                missing_short.append({"artId": aid, "textId": tid, "name": item["name"],
                                      "weaponIds": used[aid]["weaponIds"], "caption": used[aid]["text"].get("ArtsCaption")})
            gaps = [l for l in item["layers"] if not any(e["text"] for e in l["entries"])]
            if gaps:
                layer_gaps.append({"artId": aid, "textId": tid, "name": item["name"], "missingLayers": gaps})
        inventory.append(item)
    report = {"schema": "EldenNR.ArtsTextDisplayAudit.v2", "status": "STATIC_REVIEW_UI_UNVERIFIED",
              "identity": snap["identity"], "payloadWrites": 0,
              "counts": {"allDefinedArtIds": len(arts), "referencedArtIds": len(used),
                         "rawFmgLayers": len(layers), "missingShortInfoArtIds": len(missing_short),
                         "layerGapArtIds": len(layer_gaps),
                         "layerGapTextIds": len({g["textId"] for g in layer_gaps}),
                         "unicodeAnomalies": len(anomalies),
                         "hudDefaultNameMissingArtIds": len(hud_missing),
                         "hudMappedNameConflictArtIds": len(hud_conflicts)},
              "hudConsumer": {"exeSha256": "9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a",
                              "nameWrapperRva": "0xEA27E0", "nameGetterRva": "0xE5AB90",
                              "idRoute": "Current weapon instance arts ID; nonnegative stored override wins over weapon default",
                              "membersInOrder": [406, 42]},
              "boundary": "HUD reads the current instance arts ID directly, DLC member 406 then base 42. This audit covers configured/default arts IDs, not saved instance overrides or resident game FMGs. textId-based Info/Caption coverage remains a separate static review.",
              "hudDefaultNameMissing": hud_missing, "hudMappedNameConflicts": hud_conflicts,
              "missingShortInfo": missing_short, "layerGaps": layer_gaps,
              "unicodeAnomalies": anomalies, "structures": structures, "arts": inventory}
    args.out.mkdir(parents=True, exist_ok=True)
    pk.write_json(args.out / "arts-display-raw-fmg.json", raw)
    pk.write_json(args.out / "arts-display-audit.json", report)
    print(json.dumps(report["counts"], ensure_ascii=False))
    if pk._Server.proc:
        pk._Server.proc.terminate()


if __name__ == "__main__":
    main()
