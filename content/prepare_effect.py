"""Prepare the parameter and message changes for one effect. All paths are local."""
import argparse
import hashlib
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def save(path, data):
    with path.open("x", encoding="utf-8") as f:
        json.dump(data, f, ensure_ascii=False, indent=2)
        f.write("\n")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("effect", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--base", type=Path, help="Input regulation.bin")
    p.add_argument("--defs", type=Path, help="NR PARAMDEF directory for PatchParamCells")
    p.add_argument("--hks", type=Path, help="Optional local c0000.hks to patch")
    args = p.parse_args()
    data = json.loads(args.effect.read_text("utf-8-sig"))
    out = args.out.resolve()
    if "operations" in data and not args.base:
        p.error("--base is required for row operations")
    if "patches" in data and not (args.base and args.defs):
        p.error("provide --base and --defs for field changes")
    if args.hks and "hks" not in data:
        p.error("this effect has no HKS changes")
    out.mkdir(parents=True, exist_ok=False)
    if args.hks:
        sys.path.insert(0, str(ROOT / "tools/EldenNR-ComponentReplay"))
        from text_audio_batch import hks_batch
        task = dict(kind="HKS_FUNCTIONS", componentId="bloodstar", spec=data["hks"])
        result = hks_batch(ROOT, {"tasks": [task]}, args.hks, out / "c0000.hks", False)
        if result["status"] not in ("APPLIED", "ALREADY_PRESENT"):
            raise ValueError(result)
        print(result["status"])
    base = args.base.resolve() if args.base else None
    if "operations" in data:
        save(out / "rows.json", dict(schemaVersion=2, conflictPolicy="error",
             expectedInputSha256=hashlib.sha256(base.read_bytes()).hexdigest(),
             operations=data["operations"]))
        base = out / "rows.bin"
    if "patches" in data:
        save(out / "cells.json", dict(game="nr", input=str(base), output=str(out / "regulation.bin"),
             paramdefDir=str(args.defs.resolve()), patches=data["patches"]))
    if "messages" in data:
        rows = [dict(path=m["path"], member=member, id=m["row"], value=m["text"])
                for m in data["messages"] for member in m["members"]]
        if len(set((m["path"], m["member"], m["id"]) for m in rows)) != len(rows):
            raise ValueError("Duplicate FMG destination")
        save(out / "messages.json", rows)
    for name in ("names", "pool"):
        if name in data:
            save(out / (name + ".json"), data[name])


if __name__ == "__main__":
    main()

