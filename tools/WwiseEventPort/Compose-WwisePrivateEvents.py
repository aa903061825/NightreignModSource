#!/usr/bin/env python3
"""Compose private Wwise events from exact actions already present in a bank."""

from __future__ import annotations

import hashlib
import json
import sys
from copy import deepcopy
from pathlib import Path


TOOL_ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOL_ROOT / "vendor" / "yonder-1.5.2"))

from yonder import Soundbank, calc_hash  # noqa: E402
from yonder.types import Action, Event  # noqa: E402


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest().upper()


def normalized_action(action: Action) -> dict:
    data = deepcopy(action.to_dict()["body"]["Action"])
    play = data.get("params", {}).get("Play")
    if play is not None:
        play["bank_id"] = "<OWNING_BANK>"
    return data


def event_actions(bank: Soundbank, event_name: str) -> tuple[Event, list[Action]]:
    event = bank.get(event_name)
    if not isinstance(event, Event):
        raise ValueError(f"Missing source Event: {event_name}")
    actions = []
    for action_id in event.actions:
        action = bank.get(action_id)
        if not isinstance(action, Action):
            raise ValueError(f"Missing source Action: {event_name} -> {action_id}")
        actions.append(action)
    if event.action_count != len(actions):
        raise ValueError(
            f"Source Event action_count mismatch: {event_name} declares "
            f"{event.action_count}, has {len(actions)}"
        )
    return event, actions


def main() -> int:
    if len(sys.argv) != 3:
        print(
            "Usage: Compose-WwisePrivateEvents.py <config.json> <report.json>",
            file=sys.stderr,
        )
        return 2

    config_path = Path(sys.argv[1]).resolve()
    report_path = Path(sys.argv[2]).resolve()
    config = json.loads(config_path.read_text(encoding="utf-8"))
    bank_dir = Path(config["bankDir"]).resolve()
    event_specs = config.get("events", [])
    if not event_specs:
        raise ValueError("events must not be empty")

    bank_json = bank_dir / "soundbank.json"
    before_hash = sha256(bank_json)
    bank = Soundbank.load(bank_dir)
    before_nodes = len(bank.hirc.objects)
    before_nodes_by_id = {
        node.id: json.dumps(node.to_dict(), sort_keys=True, separators=(",", ":"))
        for node in bank.hirc.objects
    }
    reserved_ids = set(before_nodes_by_id)
    new_nodes = []
    reports = []

    for event_spec in event_specs:
        target_wwise_id = event_spec["targetWwiseId"]
        play_name = f"Play_{target_wwise_id}"
        stop_name = f"Stop_{target_wwise_id}"
        if bank.get(play_name) is not None or bank.get(stop_name) is not None:
            raise ValueError(f"Target private event already exists: {play_name} / {stop_name}")

        owners = {
            "play": Event.new(play_name),
            "stop": Event.new(stop_name),
        }
        action_reports = []
        for role, owner in owners.items():
            action_specs = event_spec.get(f"{role}Actions", [])
            if not action_specs:
                raise ValueError(f"{target_wwise_id} requires at least one {role} action")
            for index, action_spec in enumerate(action_specs):
                source_event_name = action_spec["sourceEvent"]
                source_index = int(action_spec.get("sourceActionIndex", 0))
                _, source_actions = event_actions(bank, source_event_name)
                if source_index < 0 or source_index >= len(source_actions):
                    raise ValueError(
                        f"Source action index out of range: {source_event_name}[{source_index}]"
                    )
                source_action = source_actions[source_index]
                if bank.get(source_action.external_id) is None:
                    raise ValueError(
                        f"Source action external HIRC target is not in the bank: "
                        f"{source_event_name}[{source_index}] -> {source_action.external_id}"
                    )

                label = f"{target_wwise_id}:{role}:{index}:{source_event_name}:{source_index}"
                new_id = calc_hash(label)
                if new_id in reserved_ids:
                    raise ValueError(f"Deterministic HIRC ID collision for {label}: {new_id}")
                reserved_ids.add(new_id)
                cloned = deepcopy(source_action)
                cloned.id = new_id
                if hasattr(cloned.params, "bank_id"):
                    cloned.params.bank_id = bank.bank_id
                owner.attach(cloned)
                new_nodes.append(cloned)
                equal = normalized_action(source_action) == normalized_action(cloned)
                if not equal:
                    raise RuntimeError(
                        f"Action semantic drift: {source_event_name}[{source_index}] -> {label}"
                    )
                action_reports.append(
                    {
                        "role": role,
                        "index": index,
                        "sourceEvent": source_event_name,
                        "sourceActionIndex": source_index,
                        "sourceActionId": source_action.id,
                        "targetActionId": cloned.id,
                        "actionType": cloned.action_type_enum.name,
                        "externalId": cloned.external_id,
                        "semanticEqualityAfterBankNormalization": equal,
                    }
                )

        for owner in owners.values():
            owner.action_count = len(owner.actions)
            if owner.id in reserved_ids:
                raise ValueError(f"Private Event ID collision: {owner.name} -> {owner.id}")
            reserved_ids.add(owner.id)
            new_nodes.append(owner)

        reports.append(
            {
                "targetWwiseId": target_wwise_id,
                "playEvent": play_name,
                "playEventId": owners["play"].id,
                "playActionCount": owners["play"].action_count,
                "stopEvent": stop_name,
                "stopEventId": owners["stop"].id,
                "stopActionCount": owners["stop"].action_count,
                "actions": action_reports,
            }
        )

    bank.add_nodes(*new_nodes)
    bank.save(backup=False)
    after_hash = sha256(bank_json)
    readback = Soundbank.load(bank_dir)
    changed_existing = []
    for node in readback.hirc.objects:
        before = before_nodes_by_id.get(node.id)
        if before is None:
            continue
        after = json.dumps(node.to_dict(), sort_keys=True, separators=(",", ":"))
        if before != after:
            changed_existing.append(node.id)
    if changed_existing:
        raise RuntimeError(f"Existing HIRC nodes changed unexpectedly: {changed_existing[:20]}")

    for event_report in reports:
        for name in (event_report["playEvent"], event_report["stopEvent"]):
            event, actions = event_actions(readback, name)
            if event.action_count != len(actions):
                raise RuntimeError(f"Readback action_count mismatch: {name}")

    report = {
        "schema": "EldenNR.WwisePrivateEventComposer.v1",
        "config": str(config_path),
        "bank": {
            "path": str(bank_dir),
            "bankId": bank.bank_id,
            "soundbankJsonSha256Before": before_hash,
            "soundbankJsonSha256After": after_hash,
            "hircNodesBefore": before_nodes,
            "hircNodesAfter": len(readback.hirc.objects),
            "newHircNodes": len(readback.hirc.objects) - before_nodes,
            "changedExistingHircNodeIds": changed_existing,
        },
        "events": reports,
        "pass": True,
    }
    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(
        f"PASS|Events={len(reports)}|NewHirc={len(readback.hirc.objects) - before_nodes}|ChangedExisting=0"
    )
    print(f"Report|{report_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
