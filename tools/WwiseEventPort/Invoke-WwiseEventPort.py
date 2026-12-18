#!/usr/bin/env python3
"""Copy a source Wwise event graph into another unpacked bank under a private ID."""

from __future__ import annotations

import hashlib
import json
import sys
from copy import deepcopy
from pathlib import Path


TOOL_ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOL_ROOT / "vendor" / "yonder-1.5.2"))

from yonder import Soundbank, calc_hash  # noqa: E402
from yonder.transfer import copy_node_structure, copy_wems  # noqa: E402
from yonder.types import Action, Event  # noqa: E402
from yonder.types.action import ActionType  # noqa: E402


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest().upper()


def deterministic_id(bank: Soundbank, label: str) -> int:
    candidate = calc_hash(label)
    if bank.get(candidate) is not None:
        raise ValueError(f"Deterministic HIRC ID collision for {label}: {candidate}")
    return candidate


def action_semantics(action: Action) -> dict:
    """Return action data normalized only for the bank ID a target must own."""
    data = deepcopy(action.to_dict()["body"]["Action"])
    play = data.get("params", {}).get("Play")
    if play is not None:
        play["bank_id"] = "<OWNING_BANK>"
    return data


def clone_action(
    source_action: Action,
    target: Soundbank,
    new_id: int,
) -> Action:
    """Clone every source action field, adapting only its ID and owning bank."""
    cloned = deepcopy(source_action)
    cloned.id = new_id
    if hasattr(cloned.params, "bank_id"):
        cloned.params.bank_id = target.bank_id
    return cloned


def main() -> int:
    if len(sys.argv) != 3:
        print("Usage: Invoke-WwiseEventPort.py <config.json> <report.json>", file=sys.stderr)
        return 2

    config_path = Path(sys.argv[1]).resolve()
    report_path = Path(sys.argv[2]).resolve()
    config = json.loads(config_path.read_text(encoding="utf-8"))
    source_dir = Path(config["sourceBankDir"]).resolve()
    target_dir = Path(config["targetBankDir"]).resolve()
    mappings = config["mappings"]
    if not mappings:
        raise ValueError("mappings must not be empty")

    source_json = source_dir / "soundbank.json"
    target_json = target_dir / "soundbank.json"
    source_before = sha256(source_json)
    target_before = sha256(target_json)
    source = Soundbank.load(source_dir)
    target = Soundbank.load(target_dir)
    target_nodes_before = len(target.hirc.objects)
    copied_wems: set[int] = set()
    mapping_reports = []

    for item in mappings:
        source_name = item["sourcePlayEvent"]
        source_stop_name = item.get(
            "sourceStopEvent",
            source_name.replace("Play_", "Stop_", 1),
        )
        target_wwise_id = item["targetWwiseId"]
        target_stop_scope = item.get("targetStopScope", "source").lower()
        if target_stop_scope not in {"source", "event", "event-object"}:
            raise ValueError(
                "targetStopScope must be source, event, or event-object: "
                f"{target_stop_scope}"
            )
        play_name = f"Play_{target_wwise_id}"
        stop_name = f"Stop_{target_wwise_id}"
        source_event = source.get(source_name)
        source_stop_event = source.get(source_stop_name)
        if not isinstance(source_event, Event):
            raise ValueError(f"Source event is missing or not Event: {source_name}")
        if not isinstance(source_stop_event, Event):
            raise ValueError(
                f"Source stop event is missing or not Event: {source_stop_name}"
            )
        if target.get(play_name) is not None or target.get(stop_name) is not None:
            raise ValueError(f"Target private event already exists: {play_name} / {stop_name}")

        source_action_groups = (
            ("play", source_event),
            ("stop", source_stop_event),
        )
        entrypoints = {}
        for role, event in source_action_groups:
            for action_id in event.actions:
                action = source.get(action_id)
                if not isinstance(action, Action):
                    raise ValueError(
                        f"Source {role} event action is missing: {event.name or event.id} -> {action_id}"
                    )
                entrypoint = source.get(action.external_id)
                if entrypoint is None or isinstance(entrypoint, Event):
                    raise ValueError(
                        "Only direct non-Event Play/Stop entrypoints are supported: "
                        f"{event.name or event.id} -> {action.external_id}"
                    )
                entrypoints[entrypoint.id] = entrypoint

        if not source_event.actions or not source_stop_event.actions or not entrypoints:
            raise ValueError(f"Source event has no playable entrypoints: {source_name}")

        play_event = Event.new(play_name)
        stop_event = Event.new(stop_name)
        new_actions = []
        action_reports = []
        for entrypoint in entrypoints.values():
            copied_wems.update(copy_node_structure(source, target, entrypoint))

        for role, source_owner, target_owner, label in (
            ("play", source_event, play_event, play_name),
            ("stop", source_stop_event, stop_event, stop_name),
        ):
            for index, source_action_id in enumerate(source_owner.actions):
                source_action = source.get(source_action_id)
                new_action = clone_action(
                    source_action,
                    target,
                    deterministic_id(target, f"{label}:{role}:{index}"),
                )
                stop_scope_adaptation = None
                if role == "stop" and new_action.action_type_enum in {
                    ActionType.StopE,
                    ActionType.StopEO,
                }:
                    before_type = new_action.action_type_enum
                    if target_stop_scope == "event":
                        new_action.action_type = ActionType.StopE.type_id
                    elif target_stop_scope == "event-object":
                        new_action.action_type = ActionType.StopEO.type_id
                    after_type = new_action.action_type_enum
                    if before_type != after_type:
                        stop_scope_adaptation = {
                            "before": before_type.name,
                            "after": after_type.name,
                            "reason": "caller-declared private-event stop scope",
                        }
                target_owner.attach(new_action)
                new_actions.append(new_action)
                source_semantics = action_semantics(source_action)
                target_semantics = action_semantics(new_action)
                action_reports.append(
                    {
                        "role": role,
                        "sourceActionId": source_action.id,
                        "targetActionId": new_action.id,
                        "sourceExternalId": source_action.external_id,
                        "targetExternalId": new_action.external_id,
                        "semanticEqualityAfterBankNormalization": source_semantics
                        == target_semantics
                        if stop_scope_adaptation is None
                        else False,
                        "declaredStopScopeAdaptation": stop_scope_adaptation,
                        "sourceSemantics": source_semantics,
                        "targetSemantics": target_semantics,
                    }
                )

        play_event.action_count = len(play_event.actions)
        stop_event.action_count = len(stop_event.actions)
        if not all(
            row["semanticEqualityAfterBankNormalization"]
            or row["declaredStopScopeAdaptation"] is not None
            for row in action_reports
        ):
            raise RuntimeError(
                f"Action semantics changed unexpectedly for {source_name} / {source_stop_name}"
            )

        target.add_nodes(play_event, stop_event, *new_actions)
        mapping_reports.append(
            {
                "sourcePlayEvent": source_name,
                "sourceStopEvent": source_stop_name,
                "sourceEventId": source_event.id,
                "sourceStopEventId": source_stop_event.id,
                "targetWwiseId": target_wwise_id,
                "targetStopScope": target_stop_scope,
                "targetPlayEvent": play_name,
                "targetPlayEventId": play_event.id,
                "targetStopEvent": stop_name,
                "targetStopEventId": stop_event.id,
                "entrypointIds": sorted(entrypoints),
                "newActionIds": [action.id for action in new_actions],
                "playActionCount": play_event.action_count,
                "stopActionCount": stop_event.action_count,
                "actionCopies": action_reports,
            }
        )

    target.save(backup=False)
    copy_wems(source, target, sorted(copied_wems))
    target_after = sha256(target_json)
    source_after = sha256(source_json)
    if source_after != source_before:
        raise RuntimeError("Source soundbank.json changed unexpectedly")

    report = {
        "schema": "EldenNR.WwiseEventPort.v1",
        "tool": {
            "yonderVersion": "1.5.2",
            "yonderCommit": "5d85f121c16bbdef8672cb02000b02f4a31021a4",
        },
        "config": str(config_path),
        "source": {
            "path": str(source_dir),
            "soundbankJsonSha256": source_before,
            "unchanged": source_after == source_before,
        },
        "target": {
            "path": str(target_dir),
            "soundbankJsonSha256Before": target_before,
            "soundbankJsonSha256After": target_after,
            "hircNodesBefore": target_nodes_before,
            "hircNodesAfter": len(target.hirc.objects),
        },
        "mappings": mapping_reports,
        "copiedWemIds": sorted(copied_wems),
        "copiedWems": [
            {
                "id": wem_id,
                "path": str(target_dir / f"{wem_id}.wem"),
                "sha256": sha256(target_dir / f"{wem_id}.wem"),
            }
            for wem_id in sorted(copied_wems)
            if (target_dir / f"{wem_id}.wem").is_file()
        ],
        "pass": True,
    }
    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(
        f"PASS|Mappings={len(mapping_reports)}|NewHirc={len(target.hirc.objects) - target_nodes_before}|Wems={len(copied_wems)}"
    )
    print(f"Report|{report_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
