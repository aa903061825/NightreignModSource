#!/usr/bin/env python3
"""Audit incoming HIRC ownership edges for the playable subtrees of Wwise events."""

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


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("bank_dir", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("wwise_ids", nargs="+")
    args = parser.parse_args()
    bank_dir = args.bank_dir.resolve()
    bank = Soundbank.load(bank_dir)

    incoming: dict[int, list[dict]] = {}
    for referrer in bank.hirc.objects:
        for path, referenced_id in referrer.get_references():
            incoming.setdefault(referenced_id, []).append(
                {
                    "referrerId": referrer.id,
                    "referrerType": getattr(referrer, "type_name", type(referrer).__name__),
                    "referrerName": getattr(referrer, "name", None),
                    "path": path,
                }
            )

    event_rows = []
    passed = True
    for wwise_id in args.wwise_ids:
        event_name = f"Play_{wwise_id}"
        event = bank.get(event_name)
        if not isinstance(event, Event):
            event_rows.append({"event": event_name, "present": False})
            passed = False
            continue
        roots = []
        subtree_ids: set[int] = set()
        for action_id in event.actions:
            action = bank.get(action_id)
            if not isinstance(action, Action):
                raise ValueError(f"Missing Action: {event_name} -> {action_id}")
            if bank.get(action.external_id) is not None:
                subtree_ids.update(
                    bank.get_subtree(action.external_id, children_only=True).nodes
                )
            roots.append(
                {
                    "actionId": action.id,
                    "actionType": action.action_type_enum.name,
                    "externalId": action.external_id,
                }
            )
        ownership = []
        for node_id in sorted(subtree_ids):
            node = bank.get(node_id)
            ownership.append(
                {
                    "nodeId": node_id,
                    "nodeType": getattr(node, "type_name", type(node).__name__),
                    "nodeName": getattr(node, "name", None),
                    "incoming": sorted(
                        incoming.get(node_id, []),
                        key=lambda row: (row["referrerId"], row["path"]),
                    ),
                }
            )
        event_rows.append(
            {
                "event": event_name,
                "eventId": event.id,
                "present": True,
                "roots": roots,
                "ownership": ownership,
            }
        )

    report = {
        "schema": "EldenNR.WwiseEventOwnershipAudit.v1",
        "bankDir": str(bank_dir),
        "soundbankJsonSha256": sha256(bank_dir / "soundbank.json"),
        "events": event_rows,
        "pass": passed,
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(
        f"{'PASS' if passed else 'FAIL'}|Events={len(event_rows)}|Report={args.output.resolve()}"
    )
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
