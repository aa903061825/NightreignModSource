#!/usr/bin/env python3
"""Prove that a remapped Wwise Play/Stop pair preserves source action semantics."""

from __future__ import annotations

import argparse
import json
import sys
from copy import deepcopy
from pathlib import Path


TOOL_ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOL_ROOT / "vendor" / "yonder-1.5.2"))

from yonder import Soundbank  # noqa: E402
from yonder.types import Action, Event  # noqa: E402


def event_actions(bank: Soundbank, event_name: str) -> tuple[Event, list[Action]]:
    event = bank.get(event_name)
    if not isinstance(event, Event):
        raise ValueError(f"Missing Event: {event_name}")
    actions = []
    for action_id in event.actions:
        action = bank.get(action_id)
        if not isinstance(action, Action):
            raise ValueError(f"Missing Action: {event_name} -> {action_id}")
        actions.append(action)
    if event.action_count != len(actions):
        raise ValueError(
            f"Event action_count mismatch: {event_name} declares {event.action_count}, has {len(actions)}"
        )
    return event, actions


def normalized_action(action: Action) -> dict:
    data = deepcopy(action.to_dict()["body"]["Action"])
    play = data.get("params", {}).get("Play")
    if play is not None:
        play["bank_id"] = "<OWNING_BANK>"
    return data


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("source_bank_dir", type=Path)
    parser.add_argument("target_bank_dir", type=Path)
    parser.add_argument("source_wwise_id")
    parser.add_argument("target_wwise_id")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()

    source = Soundbank.load(args.source_bank_dir.resolve())
    target = Soundbank.load(args.target_bank_dir.resolve())
    report = {
        "schema": "EldenNR.WwiseEventPairSemanticAudit.v1",
        "sourceBank": str(args.source_bank_dir.resolve()),
        "targetBank": str(args.target_bank_dir.resolve()),
        "pairs": [],
    }
    passed = True
    for prefix in ("Play", "Stop"):
        source_name = f"{prefix}_{args.source_wwise_id}"
        target_name = f"{prefix}_{args.target_wwise_id}"
        source_event, source_actions = event_actions(source, source_name)
        target_event, target_actions = event_actions(target, target_name)
        action_count_equal = len(source_actions) == len(target_actions)
        rows = []
        for index in range(max(len(source_actions), len(target_actions))):
            if index >= len(source_actions) or index >= len(target_actions):
                rows.append({"index": index, "equal": False})
                continue
            source_action = source_actions[index]
            target_action = target_actions[index]
            source_data = normalized_action(source_action)
            target_data = normalized_action(target_action)
            bank_ids_valid = True
            if prefix == "Play":
                bank_ids_valid = (
                    getattr(source_action.params, "bank_id", None) == source.bank_id
                    and getattr(target_action.params, "bank_id", None) == target.bank_id
                )
            equal = source_data == target_data and bank_ids_valid
            rows.append(
                {
                    "index": index,
                    "sourceActionId": source_action.id,
                    "targetActionId": target_action.id,
                    "bankIdsValid": bank_ids_valid,
                    "semanticEqualityAfterBankNormalization": equal,
                    "source": source_data,
                    "target": target_data,
                }
            )
        pair_pass = action_count_equal and all(row.get("semanticEqualityAfterBankNormalization", False) for row in rows)
        passed = passed and pair_pass
        report["pairs"].append(
            {
                "sourceEvent": source_name,
                "sourceEventId": source_event.id,
                "targetEvent": target_name,
                "targetEventId": target_event.id,
                "sourceActionCount": len(source_actions),
                "targetActionCount": len(target_actions),
                "pass": pair_pass,
                "actions": rows,
            }
        )

    report["pass"] = passed
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"{'PASS' if passed else 'FAIL'}|Pairs=2|Report={args.output.resolve()}")
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
