#!/usr/bin/env python3
"""Write a focused Play/Stop action and playable-subtree audit for Wwise events."""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path


TOOL_ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOL_ROOT / "vendor" / "yonder-1.5.2"))

from yonder import Soundbank  # noqa: E402
from yonder.types import Action, Event  # noqa: E402


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest().upper()


def audit_event(bank: Soundbank, event_name: str) -> dict:
    event = bank.get(event_name)
    if not isinstance(event, Event):
        return {"event": event_name, "present": False}
    action_rows = []
    subtree_ids: set[int] = set()
    for index, action_id in enumerate(event.actions):
        action = bank.get(action_id)
        if not isinstance(action, Action):
            raise ValueError(f"Missing Action: {event_name} -> {action_id}")
        entrypoint = bank.get(action.external_id)
        if entrypoint is not None and not isinstance(entrypoint, Event):
            subtree_ids.update(bank.get_subtree(entrypoint, children_only=True).nodes)
        action_rows.append(
            {
                "index": index,
                "id": action.id,
                "type": action.action_type_enum.name,
                "externalId": action.external_id,
                "data": action.to_dict()["body"]["Action"],
            }
        )
    nodes = []
    for node_id in sorted(subtree_ids):
        node = bank.get(node_id)
        nodes.append(
            {
                "id": node_id,
                "type": getattr(node, "type_name", type(node).__name__),
                "name": getattr(node, "name", None),
                "references": [
                    {"path": path, "id": reference}
                    for path, reference in node.get_references()
                ],
                "data": node.to_dict().get("body"),
            }
        )
    return {
        "event": event_name,
        "eventId": event.id,
        "present": True,
        "declaredActionCount": event.action_count,
        "actualActionCount": len(action_rows),
        "actions": action_rows,
        "playableSubtree": nodes,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("bank_dir", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("wwise_ids", nargs="+")
    args = parser.parse_args()
    bank_dir = args.bank_dir.resolve()
    bank = Soundbank.load(bank_dir)
    events = []
    passed = True
    for wwise_id in args.wwise_ids:
        for prefix in ("Play", "Stop"):
            row = audit_event(bank, f"{prefix}_{wwise_id}")
            events.append(row)
            passed = passed and row["present"] and (
                row["declaredActionCount"] == row["actualActionCount"]
            )
    report = {
        "schema": "EldenNR.WwiseEventGraphAudit.v1",
        "bankDir": str(bank_dir),
        "soundbankJsonSha256": sha256(bank_dir / "soundbank.json"),
        "bankId": bank.bank_id,
        "events": events,
        "pass": passed,
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(
        f"{'PASS' if passed else 'FAIL'}|WwiseIds={len(args.wwise_ids)}|Events={len(events)}|Report={args.output.resolve()}"
    )
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
