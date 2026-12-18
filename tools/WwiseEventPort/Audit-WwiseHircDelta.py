#!/usr/bin/env python3
"""Canonical read-only HIRC object delta audit for unpacked rewwise JSON."""

import argparse
import hashlib
import json
from collections import Counter
from pathlib import Path


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def normalize(value):
    if isinstance(value, float):
        return float(format(value, ".15g"))
    if isinstance(value, list):
        return [normalize(item) for item in value]
    if isinstance(value, dict):
        return {key: normalize(item) for key, item in value.items()}
    return value


def load(path: Path):
    raw = path.read_bytes()
    document = json.loads(raw)
    objects = None
    for section in document["sections"]:
        body = section.get("body", {})
        if "HIRC" in body:
            objects = body["HIRC"]["objects"]
            break
    if objects is None:
        raise ValueError(f"No HIRC section in {path}")

    by_id = {}
    for obj in objects:
        id_dict = obj["id"]
        id_kind, id_value = next(iter(id_dict.items()))
        key = f"{id_kind}:{id_value}"
        if key in by_id:
            raise ValueError(f"Duplicate HIRC ID {key} in {path}")
        body_dict = obj.get("body", {})
        node_type = next(iter(body_dict.keys()), f"BodyType{obj.get('body_type')}")
        canonical = json.dumps(normalize(obj), ensure_ascii=False, sort_keys=True, separators=(",", ":")).encode("utf-8")
        by_id[key] = {
            "idKind": id_kind,
            "id": id_value,
            "type": node_type,
            "sha256": sha256_bytes(canonical),
        }
    return raw, by_id


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("baseline")
    parser.add_argument("candidate")
    parser.add_argument("output")
    args = parser.parse_args()
    baseline_path = Path(args.baseline).resolve()
    candidate_path = Path(args.candidate).resolve()
    output_path = Path(args.output).resolve()
    baseline_raw, baseline = load(baseline_path)
    candidate_raw, candidate = load(candidate_path)

    added_keys = sorted(candidate.keys() - baseline.keys())
    removed_keys = sorted(baseline.keys() - candidate.keys())
    changed_keys = sorted(
        key for key in baseline.keys() & candidate.keys()
        if baseline[key]["sha256"] != candidate[key]["sha256"]
    )
    added = [candidate[key] for key in added_keys]
    removed = [baseline[key] for key in removed_keys]
    changed = [
        {
            "idKind": baseline[key]["idKind"],
            "id": baseline[key]["id"],
            "typeBefore": baseline[key]["type"],
            "typeAfter": candidate[key]["type"],
            "sha256Before": baseline[key]["sha256"],
            "sha256After": candidate[key]["sha256"],
        }
        for key in changed_keys
    ]

    report = {
        "schema": "EldenNR.WwiseHircDelta.v1",
        "canonicalFloatRule": "IEEE float values formatted to 15 significant digits to suppress rewwise round-trip noise only",
        "baseline": {
            "path": str(baseline_path),
            "sha256": sha256_bytes(baseline_raw),
            "hircObjects": len(baseline),
        },
        "candidate": {
            "path": str(candidate_path),
            "sha256": sha256_bytes(candidate_raw),
            "hircObjects": len(candidate),
        },
        "addedCount": len(added),
        "removedCount": len(removed),
        "changedExistingCount": len(changed),
        "addedByType": dict(sorted(Counter(item["type"] for item in added).items())),
        "removedByType": dict(sorted(Counter(item["type"] for item in removed).items())),
        "changedExistingByType": dict(sorted(Counter(item["typeAfter"] for item in changed).items())),
        "existingEventObjectsChanged": sum(1 for item in changed if item["typeAfter"] == "Event"),
        "added": added,
        "removed": removed,
        "changedExisting": changed,
    }
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    print(
        f"PASS|Added={len(added)}|Removed={len(removed)}|ChangedExisting={len(changed)}|ExistingEventsChanged={report['existingEventObjectsChanged']}"
    )
    print(f"Report|{output_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
