#!/usr/bin/env python3
"""Transfer named Wwise events and their playable graphs under their original IDs."""

from __future__ import annotations

import hashlib
import json
import sys
import shutil
from copy import deepcopy
from pathlib import Path


TOOL_ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOL_ROOT / "vendor" / "yonder-1.5.2"))

from yonder import Soundbank  # noqa: E402
from yonder.transfer import copy_wems  # noqa: E402
from yonder.types import Action, Event, MusicTrack, Sound  # noqa: E402


DEFAULT_SHARED_TYPES = {
    "ActorMixer",
    "Attenuation",
    "AuxiliaryBus",
    "Bus",
    "EffectCustom",
}


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest().upper()


def semantic(node) -> str:
    return json.dumps(node.to_dict(), sort_keys=True, separators=(",", ":"), default=str)


def clone_for_target(node, target: Soundbank):
    cloned = deepcopy(node)
    if isinstance(cloned, Action) and hasattr(cloned.params, "bank_id"):
        if cloned.params.bank_id not in (None, 0):
            cloned.params.bank_id = target.bank_id
    return cloned


def main() -> int:
    if len(sys.argv) != 3:
        print(
            "Usage: Invoke-WwiseExactEventTransfer.py <config.json> <report.json>",
            file=sys.stderr,
        )
        return 2

    config_path = Path(sys.argv[1]).resolve()
    report_path = Path(sys.argv[2]).resolve()
    config = json.loads(config_path.read_text(encoding="utf-8"))
    source_dir = Path(config["sourceBankDir"]).resolve()
    target_dir = Path(config["targetBankDir"]).resolve()
    event_names = list(dict.fromkeys(config["eventNames"]))
    if not event_names:
        raise ValueError("eventNames must not be empty")
    shared_types = set(config.get("sharedCollisionTypes", DEFAULT_SHARED_TYPES))

    source_json = source_dir / "soundbank.json"
    target_json = target_dir / "soundbank.json"
    source_before = sha256(source_json)
    target_before = sha256(target_json)
    expected_target = config.get("expectedTargetJsonSha256")
    if expected_target and target_before.lower() != expected_target.lower():
        raise ValueError("Target JSON hash precondition mismatch")
    media_id_map = {int(k): int(v) for k, v in config.get("mediaIdMap", {}).items()}
    if any(not (0 <= k <= 0xFFFFFFFF and 0 <= v <= 0xFFFFFFFF) or k == v
           for k, v in media_id_map.items()) or len(set(media_id_map.values())) != len(media_id_map):
        raise ValueError("mediaIdMap requires distinct, non-identity uint32 mappings")
    for new_id in media_id_map.values():
        if (target_dir / f"{new_id}.wem").exists():
            raise ValueError(f"Reserved media ID is occupied: {new_id}")
    source = Soundbank.load(source_dir)
    target = Soundbank.load(target_dir)
    target_nodes_before = len(target.hirc.objects)
    existing_events_before = {
        node.id: semantic(node)
        for node in target.hirc.objects
        if isinstance(node, Event)
    }
    selected_event_ids: set[int] = set()
    allowed_changed_nodes: set[int] = set()
    copied_wems: set[int] = set()
    event_reports = []
    collision_reports = []
    parent_reports = []
    staged_nodes = {}
    remapped_sound_nodes = {}

    def get_target_node(node_id):
        return staged_nodes.get(node_id, target.get(node_id))

    def stage_node(node) -> None:
        staged_nodes[node.id] = node

    def transfer_graph_node(source_node) -> None:
        cloned = clone_for_target(source_node, target)
        if isinstance(source_node, MusicTrack) and set(source_node.source_ids) & set(media_id_map):
            raise ValueError("mediaIdMap currently supports Sound nodes, not MusicTrack")
        if isinstance(source_node, Sound) and source_node.source_id in media_id_map:
            if target.get(source_node.id) is not None:
                raise ValueError("Media remap cannot alter a pre-existing Sound node")
            cloned.bank_source_data.media_information.source_id = media_id_map[source_node.source_id]
            remapped_sound_nodes[cloned.id] = (source_node.source_id, cloned.source_id)
        existing = get_target_node(cloned.id)
        if existing is None:
            stage_node(cloned)
            allowed_changed_nodes.add(cloned.id)
            collision_reports.append(
                {
                    "nodeId": cloned.id,
                    "nodeType": type(cloned).__name__,
                    "decision": "ADD_MISSING",
                }
            )
            return
        if semantic(existing) == semantic(cloned):
            collision_reports.append(
                {
                    "nodeId": cloned.id,
                    "nodeType": type(cloned).__name__,
                    "decision": "KEEP_SEMANTIC_MATCH",
                }
            )
            return
        if type(cloned).__name__ in shared_types:
            collision_reports.append(
                {
                    "nodeId": cloned.id,
                    "nodeType": type(cloned).__name__,
                    "decision": "KEEP_TARGET_SHARED_OWNER",
                }
            )
            return
        stage_node(cloned)
        allowed_changed_nodes.add(cloned.id)
        collision_reports.append(
            {
                "nodeId": cloned.id,
                "nodeType": type(cloned).__name__,
                "decision": "REPLACE_WITH_SOURCE",
            }
        )

    for event_name in event_names:
        source_event = source.get(event_name)
        if not isinstance(source_event, Event):
            raise ValueError(f"Source event is missing or not Event: {event_name}")
        selected_event_ids.add(source_event.id)
        target_event_before = target.get(event_name)
        if target_event_before is not None and not isinstance(target_event_before, Event):
            raise ValueError(f"Target name is occupied by a non-Event: {event_name}")

        direct_action_reports = []
        for action_id in source_event.actions:
            source_action = source.get(action_id)
            if not isinstance(source_action, Action):
                raise ValueError(f"Source event action is missing: {event_name} -> {action_id}")
            entrypoint = source.get(source_action.external_id)
            if entrypoint is None:
                raise ValueError(
                    f"Source action entrypoint is missing: {event_name} -> {source_action.external_id}"
                )
            subtree = source.get_subtree(entrypoint, False)
            for node_id in subtree.nodes:
                source_node = source.get(node_id)
                if source_node is None:
                    continue
                if isinstance(source_node, Sound):
                    copied_wems.add(source_node.source_id)
                elif isinstance(source_node, MusicTrack):
                    copied_wems.update(source_node.source_ids)
                transfer_graph_node(source_node)

            try:
                parent_chain = source.get_parent_chain(entrypoint)
            except ValueError:
                parent_chain = []
                parent_reports.append(
                    {
                        "event": event_name,
                        "entrypointId": entrypoint.id,
                        "decision": "NO_PARENTABLE_CHAIN",
                    }
                )
            up_child = get_target_node(entrypoint.id)
            for parent_id in parent_chain:
                source_parent = source.get(parent_id)
                target_parent = get_target_node(parent_id)
                if target_parent is not None:
                    if hasattr(target_parent, "children"):
                        before_children = set(target_parent.children)
                        target_parent.children.add(up_child.id)
                        if set(target_parent.children) != before_children:
                            allowed_changed_nodes.add(target_parent.id)
                    parent_reports.append(
                        {
                            "event": event_name,
                            "entrypointId": entrypoint.id,
                            "parentId": parent_id,
                            "decision": "ATTACH_TO_EXISTING_PARENT",
                        }
                    )
                    break
                cloned_parent = clone_for_target(source_parent, target)
                if not hasattr(cloned_parent, "children"):
                    raise ValueError(
                        f"Missing parent node cannot own children: {event_name} -> {parent_id}"
                    )
                cloned_parent.children.clear()
                cloned_parent.children.add(up_child.id)
                stage_node(cloned_parent)
                allowed_changed_nodes.add(cloned_parent.id)
                up_child = cloned_parent
                parent_reports.append(
                    {
                        "event": event_name,
                        "entrypointId": entrypoint.id,
                        "parentId": parent_id,
                        "decision": "ADD_PARENT",
                    }
                )

            cloned_action = clone_for_target(source_action, target)
            stage_node(cloned_action)
            allowed_changed_nodes.add(cloned_action.id)
            direct_action_reports.append(
                {
                    "sourceActionId": source_action.id,
                    "targetActionId": cloned_action.id,
                    "sourceExternalId": source_action.external_id,
                    "targetExternalId": cloned_action.external_id,
                }
            )

        cloned_event = deepcopy(source_event)
        stage_node(cloned_event)
        allowed_changed_nodes.add(cloned_event.id)
        event_reports.append(
            {
                "eventName": event_name,
                "eventId": cloned_event.id,
                "targetDisposition": (
                    "REPLACED_EXISTING" if target_event_before is not None else "ADDED_MISSING"
                ),
                "actions": direct_action_reports,
            }
        )

    remaining = dict(staged_nodes)
    target.hirc.objects = [
        remaining.pop(node.id, node) for node in target.hirc.objects
    ]
    target.hirc.objects.extend(remaining.values())
    target._regenerate_index_table()

    # Explicit repair of a proven nested playable node. Never replace its
    # target-owned volume or playable subtree to obtain parent membership.
    explicit_parent_checks = []
    for request in config.get("parentMembershipRepairs", []):
        child_id = int(request["childNodeId"])
        parent_id = int(request["parentNodeId"])
        source_child = source.get(child_id)
        target_child = target.get(child_id)
        source_parent = source.get(parent_id)
        target_parent = target.get(parent_id)
        if any(node is None for node in (source_child, target_child, source_parent, target_parent)):
            raise ValueError("Parent repair node is missing")
        source_chain = list(source.get_parent_chain(source_child))
        target_chain = list(target.get_parent_chain(target_child))
        if not source_chain or not target_chain or source_chain[0] != parent_id or target_chain[0] != parent_id:
            raise ValueError("Parent repair must match the exact source and target direct parent")
        if not hasattr(source_parent, "children") or child_id not in source_parent.children:
            raise ValueError("Source parent does not register the declared child")
        if not hasattr(target_parent, "children"):
            raise ValueError("Target parent cannot register children")
        child_before = semantic(target_child)
        expected_parent = deepcopy(target_parent)
        expected_parent.children.add(child_id)
        target_parent.children.add(child_id)
        allowed_changed_nodes.add(parent_id)
        explicit_parent_checks.append((child_id, parent_id, child_before, semantic(expected_parent)))
        parent_reports.append({"childNodeId": child_id, "parentId": parent_id,
                               "decision": "EXPLICIT_SOURCE_PROVEN_PARENT_MEMBERSHIP",
                               "targetChildSemanticsPreserved": True})

    # Preflight every selected media identity before writing JSON or WEMs.
    # Cross-game media IDs may coincide while the waveforms are different.
    if not set(media_id_map) <= copied_wems:
        raise ValueError("mediaIdMap contains an unselected source media ID")
    if not set(media_id_map) <= {pair[0] for pair in remapped_sound_nodes.values()}:
        raise ValueError("mediaIdMap has no selected Sound consumer")
    media_transfers = []
    protected_media = {}
    for source_id in sorted(copied_wems):
        destination_id = media_id_map.get(source_id, source_id)
        src = source_dir / f"{source_id}.wem"
        dst = target_dir / f"{destination_id}.wem"
        if not src.is_file():
            if source_id in media_id_map:
                raise ValueError(f"Mapped source WEM is missing: {source_id}")
            continue  # Source procedural/silence nodes can have no embedded WEM.
        digest = sha256(src)
        if dst.is_file():
            protected_media[destination_id] = sha256(dst)
            if protected_media[destination_id] != digest:
                raise ValueError(f"WEM identity collision requires explicit mediaIdMap: {source_id}")
        if source_id in media_id_map and (target_dir / f"{source_id}.wem").is_file():
            protected_media[source_id] = sha256(target_dir / f"{source_id}.wem")
        media_transfers.append((source_id, destination_id, src, dst, digest))
    expected_remapped_sounds = {node_id: semantic(target.get(node_id)) for node_id in remapped_sound_nodes}
    for source_id, destination_id, src, dst, digest in media_transfers:
        if not dst.exists():
            shutil.copyfile(src, dst)
    target.save(backup=False)
    source_after = sha256(source_json)
    target_after = sha256(target_json)
    if source_after != source_before:
        raise RuntimeError("Source soundbank.json changed unexpectedly")

    verified = Soundbank.load(target_dir)
    for media_id, digest in protected_media.items():
        if sha256(target_dir / f"{media_id}.wem") != digest:
            raise RuntimeError(f"Protected original WEM changed: {media_id}")
    for source_id, destination_id, src, dst, digest in media_transfers:
        if sha256(src) != digest or sha256(dst) != digest:
            raise RuntimeError(f"Media transfer byte readback mismatch: {source_id} -> {destination_id}")
    for node_id, expected in expected_remapped_sounds.items():
        if semantic(verified.get(node_id)) != expected:
            raise RuntimeError(f"Media-remapped Sound readback mismatch: {node_id}")
    for child_id, parent_id, child_before, expected_parent in explicit_parent_checks:
        if semantic(verified.get(child_id)) != child_before or semantic(verified.get(parent_id)) != expected_parent:
            raise RuntimeError("Explicit parent-membership readback changed protected semantics")
    existing_event_changes = []
    for event_id, before in existing_events_before.items():
        after_node = verified.get(event_id)
        if after_node is None:
            raise RuntimeError(f"Pre-existing target Event disappeared: {event_id}")
        after = semantic(after_node)
        if after != before:
            existing_event_changes.append(event_id)
    unexpected_event_changes = sorted(
        set(existing_event_changes) - selected_event_ids
    )
    if unexpected_event_changes:
        raise RuntimeError(
            f"Unselected target Events changed: {unexpected_event_changes}"
        )
    for event_name in event_names:
        source_event = source.get(event_name)
        target_event = verified.get(event_name)
        if not isinstance(target_event, Event):
            raise RuntimeError(f"Transferred target Event is missing: {event_name}")
        if target_event.id != source_event.id or list(target_event.actions) != list(
            source_event.actions
        ):
            raise RuntimeError(f"Transferred Event readback mismatch: {event_name}")

    report = {
        "schema": "EldenNR.WwiseExactEventTransfer.v1",
        "config": str(config_path),
        "source": {
            "path": str(source_dir),
            "soundbankJsonSha256": source_before,
            "unchanged": True,
        },
        "target": {
            "path": str(target_dir),
            "soundbankJsonSha256Before": target_before,
            "soundbankJsonSha256After": target_after,
            "hircNodesBefore": target_nodes_before,
            "hircNodesAfter": len(verified.hirc.objects),
        },
        "sharedCollisionTypes": sorted(shared_types),
        "events": event_reports,
        "collisions": collision_reports,
        "parentIntegration": parent_reports,
        "sourceWemIds": sorted(copied_wems),
        "mediaIdMap": media_id_map,
        "mediaRemappedSoundNodes": {str(k): {"sourceMediaId": v[0], "targetMediaId": v[1]}
                                    for k, v in remapped_sound_nodes.items()},
        "protectedExistingMediaSha256": protected_media,
        "copiedWemIds": sorted({media_id_map.get(i, i) for i in copied_wems}),
        "copiedWems": [
            {
                "id": wem_id,
                "path": str(target_dir / f"{wem_id}.wem"),
                "sha256": sha256(target_dir / f"{wem_id}.wem"),
            }
            for wem_id in sorted({media_id_map.get(i, i) for i in copied_wems})
            if (target_dir / f"{wem_id}.wem").is_file()
        ],
        "existingEventChanges": sorted(existing_event_changes),
        "unexpectedExistingEventChanges": unexpected_event_changes,
        "allowedChangedNodeIds": sorted(allowed_changed_nodes),
        "pass": True,
    }
    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(
        f"PASS|Events={len(event_reports)}|Wems={len(copied_wems)}|"
        f"NewHirc={len(verified.hirc.objects) - target_nodes_before}"
    )
    print(f"Report|{report_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
