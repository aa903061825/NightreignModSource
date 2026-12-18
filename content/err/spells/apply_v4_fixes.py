"""Apply the final healing and cleanse fixes to param-rows-final.json.

- AtkParam_Pc 12340007 (Minor Erdtree heal hit, donor NR 64411 = friendly-only): selfTarget 1 like ER 210667000, so the caster heals too.
- SpEffectParam 12320006/12320007 (Lord's Aid self 120 s / ally 180 s): the rot/frost/madness cleanse 12320008 ran through
  replaceSpEffectId, i.e. only when the buff expired (never if recast first). Back to ERR 1644109/1644119's design: a cycle
  during the buff (cycleOccurrenceSpEffectId every 0.25 s; ERR fans out through 1644120/1644121 every 0.06 s).
- SpEffectParam 12320007: effectTargetFriendlyTarget 1 / effectTargetSelfTarget 0 like ERR 1644119 (it rides bullet 12330025,
  atk 64411 = friendlyTarget). The donor's self-only flags meant teammates never got the +150 resistances.
- SpEffectParam 12320008..12320010 (the 0 s cleanse chain): isDisableNetSync 1. A synced row is sent to the room on every add;
  at 4 adds per second per player that is needless traffic, and status buildup is the owner's machine's business anyway.
"""
import json
import shutil
from pathlib import Path

W = Path(__file__).resolve().parent
PF = W / "param-rows-final.json"
rows = json.loads(PF.read_text("utf-8-sig"))

SET = {
    ("AtkParam_Pc", 12340007): {"selfTarget": 1},
    ("SpEffectParam", 12320006): {"replaceSpEffectId": -1, "cycleOccurrenceSpEffectId": 12320008, "motionInterval": 0.25},
    ("SpEffectParam", 12320007): {"replaceSpEffectId": -1, "cycleOccurrenceSpEffectId": 12320008, "motionInterval": 0.25,
                                  "effectTargetFriendlyTarget": 1, "effectTargetSelfTarget": 0},
    ("SpEffectParam", 12320008): {"isDisableNetSync": 1},
    ("SpEffectParam", 12320009): {"isDisableNetSync": 1},
    ("SpEffectParam", 12320010): {"isDisableNetSync": 1},
}
done = set()
for r in rows:
    key = (r["table"], r["rowId"])
    if key not in SET:
        continue
    assert r["operation"] == "added" and "fields" in r, key
    fields = r["fields"]
    for name, value in SET[key].items():
        hit = [f for f in fields if f["field"] == name]
        if hit:
            hit[0]["after"] = value
        else:
            fields.append({"field": name, "after": value})
    done.add(key)
assert done == set(SET), set(SET) - done
PF.write_text(json.dumps(rows, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
print("v4 param fixes:", sorted(done))
