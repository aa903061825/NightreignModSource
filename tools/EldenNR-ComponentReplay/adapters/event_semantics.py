"""Typed EMEVD event-state merge. No binary editing or integer scanning.

Instruction parameter bindings travel with their instruction. Ambiguous alignment
and unproven relative branch relocation stop one event, not the physical file.
"""
from __future__ import annotations

import base64
import copy
import difflib
import json
import sys
from array import array
from pathlib import Path


class NarrowConflict(ValueError):
    def __init__(self, reason, details=None):
        super().__init__(reason)
        self.reason, self.details = reason, details


def canonical(value):
    return json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=False)


def nodes(state):
    if state is None:
        return None
    if set(state) != {"id", "rest", "instructions", "parameters"}:
        raise NarrowConflict("UNSUPPORTED_EVENT_STATE_FIELDS", sorted(state))
    result = []
    for index, instruction in enumerate(state["instructions"]):
        if set(instruction) != {"bank", "id", "layer", "args"}:
            raise NarrowConflict("UNSUPPORTED_INSTRUCTION_FIELDS", index)
        try:
            base64.b64decode(instruction["args"], validate=True)
        except (ValueError, TypeError) as error:
            raise NarrowConflict("INVALID_INSTRUCTION_ARGUMENTS", index) from error
        result.append({"instruction": copy.deepcopy(instruction), "parameters": []})
    for parameter in state["parameters"]:
        if set(parameter) != {"InstructionIndex", "TargetStartByte", "SourceStartByte", "ByteCount", "UnkID"}:
            raise NarrowConflict("UNSUPPORTED_PARAMETER_FIELDS", sorted(parameter))
        index = parameter["InstructionIndex"]
        if not isinstance(index, int) or not 0 <= index < len(result):
            raise NarrowConflict("INVALID_PARAMETER_INSTRUCTION_INDEX", parameter)
        start, count = parameter["TargetStartByte"], parameter["ByteCount"]
        length = len(base64.b64decode(result[index]["instruction"]["args"]))
        if start < 0 or count <= 0 or start + count > length or parameter["SourceStartByte"] < 0:
            raise NarrowConflict("INVALID_PARAMETER_BYTE_RANGE", parameter)
        if any(start < other["TargetStartByte"] + other["ByteCount"] and other["TargetStartByte"] < start + count
               for other in result[index]["parameters"]):
            raise NarrowConflict("OVERLAPPING_PARAMETER_MAPPINGS", parameter)
        result[index]["parameters"].append({k: v for k, v in parameter.items() if k != "InstructionIndex"})
    for node in result:
        node["parameters"].sort(key=canonical)
    return result


def from_nodes(event_id, rest, sequence):
    state = {"id": event_id, "rest": rest, "instructions": [], "parameters": []}
    for index, node in enumerate(sequence):
        state["instructions"].append(copy.deepcopy(node["instruction"]))
        state["parameters"].extend(dict(InstructionIndex=index, **p) for p in node["parameters"])
    # Mapping ranges do not overlap, so ordering is immaterial; stable source
    # argument order matches the usual writer order without losing any binding.
    state["parameters"].sort(key=lambda p: (p["SourceStartByte"], p["InstructionIndex"], p["TargetStartByte"], p["ByteCount"], p["UnkID"]))
    nodes(state)
    return state


def event_key(state):
    return canonical(None if state is None else {"id": state["id"], "rest": state["rest"], "nodes": nodes(state)})


def edits(base, changed):
    return [{"start": a, "end": b, "newStart": c, "newEnd": d, "nodes": changed[c:d]}
            for tag, a, b, c, d in difflib.SequenceMatcher(None, base, changed, autojunk=False).get_opcodes()
            if tag != "equal"]


def forced_positions(base, changed, positions):
    """Prove positions have the same mate in *every* optimal LCS alignment."""
    n, m = len(base), len(changed)
    if n * m > 4_000_000:
        raise NarrowConflict("ALIGNMENT_PROOF_LIMIT", {"before": n, "target": m})
    prefix = [array("I", [0]) * (m + 1) for _ in range(n + 1)]
    suffix = [array("I", [0]) * (m + 1) for _ in range(n + 1)]
    for i in range(n):
        for j in range(m):
            prefix[i + 1][j + 1] = prefix[i][j] + 1 if base[i] == changed[j] else max(prefix[i][j + 1], prefix[i + 1][j])
    for i in range(n - 1, -1, -1):
        for j in range(m - 1, -1, -1):
            suffix[i][j] = suffix[i + 1][j + 1] + 1 if base[i] == changed[j] else max(suffix[i + 1][j], suffix[i][j + 1])
    total = prefix[n][m]
    result = {}
    for i in positions:
        if not 0 <= i < n:
            continue
        mates = [j for j in range(m) if base[i] == changed[j] and prefix[i][j] + 1 + suffix[i + 1][j + 1] == total]
        optional = any(prefix[i][j] + suffix[i + 1][j] == total for j in range(m + 1))
        result[i] = mates[0] if len(mates) == 1 and not optional else None
    return result


def overlapping(a, b):
    x, y, u, v = a["start"], a["end"], b["start"], b["end"]
    if x == y and u == v:
        return x == u
    if x == y:
        return u < x < v
    if u == v:
        return x < u < y
    return x < v and u < y


def subsequence_locations(needle, haystack):
    return [i for i in range(len(haystack) - len(needle) + 1) if haystack[i:i + len(needle)] == needle]


def merge_sequences(before_nodes, after_nodes, target_nodes):
    before, after, target = [[canonical(n) for n in seq] for seq in (before_nodes, after_nodes, target_nodes)]
    if target == after:
        return target_nodes, {"mode": "SAME_INSTRUCTIONS_REUSED", "hunks": 0}
    if target == before:
        return after_nodes, {"mode": "SOURCE_DELTA", "hunks": len(edits(before, after))}
    ours, theirs = edits(before, after), edits(before, target)
    pending = []
    reused = 0
    for own in ours:
        collisions = [other for other in theirs if overlapping(own, other)]
        if collisions:
            other = collisions[0]
            exact = (len(collisions) == 1 and own["start"] == other["start"] and own["end"] == other["end"]
                     and own["nodes"] == other["nodes"])
            inserted_present = (len(collisions) == 1 and own["start"] == own["end"] == other["start"] == other["end"]
                                and len(subsequence_locations(own["nodes"], other["nodes"])) == 1)
            if exact or inserted_present:
                reused += 1
                continue
            raise NarrowConflict("INSTRUCTION_DELTA_CONFLICT", {"sourceRange": [own["start"], own["end"]],
                                 "targetRanges": [[c["start"], c["end"]] for c in collisions]})
        pending.append(own)
    if not pending:
        return target_nodes, {"mode": "OWNED_HUNKS_REUSED", "hunks": 0, "reusedHunks": reused}
    anchors = {i for edit in pending for i in (edit["start"] - 1, edit["end"]) if 0 <= i < len(before)}
    affected = anchors | {i for edit in pending for i in range(edit["start"], edit["end"])}
    for label, sequence, positions in (("source", after, anchors), ("target", target, affected)):
        proof = forced_positions(before, sequence, positions)
        ambiguous = [i for i, mate in proof.items() if mate is None]
        if ambiguous:
            raise NarrowConflict("AMBIGUOUS_INSTRUCTION_ALIGNMENT", {"side": label, "beforeIndices": ambiguous})
    union = sorted(theirs + pending, key=lambda edit: (edit["start"], edit["end"]))
    cursor, merged = 0, []
    for edit in union:
        if edit["start"] < cursor:
            raise NarrowConflict("INSTRUCTION_EDIT_ORDER_CONFLICT", [edit["start"], cursor])
        merged.extend(before[cursor:edit["start"]])
        merged.extend(edit["nodes"])
        cursor = edit["end"]
    merged.extend(before[cursor:])
    return [json.loads(n) for n in merged], {"mode": "THREE_WAY_INSTRUCTIONS", "hunks": len(pending), "reusedHunks": reused,
                                          "targetEditsPreserved": len(theirs)}


def branch_catalog(path):
    document = json.loads(Path(path).read_text(encoding="utf-8-sig"))
    known, relative = set(), set()
    for bank in document["main_classes"]:
        for instruction in bank["instrs"]:
            key = (bank["index"], instruction["index"])
            known.add(key)
            matching = [i for i, arg in enumerate(instruction["args"]) if arg["name"] == "Number Of Skipped Lines"]
            if matching:
                if matching != [0] or instruction["args"][0]["type"] != 0:
                    raise NarrowConflict("UNSUPPORTED_BRANCH_SCHEMA", key)
                relative.add(key)
    return known, relative


def guard_branches(source_nodes, merged_nodes, catalog, only=None):
    """Do not guess skip counts when unrelated edits alter a branch span."""
    known, relative = catalog
    source, merged = [canonical(n) for n in source_nodes], [canonical(n) for n in merged_nodes]
    if source == merged:
        return
    branches = []
    for i, node in enumerate(source_nodes):
        if only is not None and i not in only:
            continue
        ins = node["instruction"]
        key = ins["bank"], ins["id"]
        if 1000 <= key[0] < 2000 and key not in known:
            raise NarrowConflict("UNKNOWN_CONTROL_INSTRUCTION", {"instructionIndex": i, "bank": key[0], "id": key[1]})
        if key in relative:
            raw = base64.b64decode(ins["args"])
            if not raw:
                raise NarrowConflict("INVALID_RELATIVE_BRANCH_ARGUMENTS", i)
            if any(p["TargetStartByte"] == 0 for p in node["parameters"]):
                raise NarrowConflict("PARAMETERIZED_BRANCH_RELOCATION_UNSUPPORTED", i)
            destination = i + 1 + raw[0]
            if destination > len(source):
                raise NarrowConflict("INVALID_RELATIVE_BRANCH_DESTINATION", {"instructionIndex": i, "destination": destination})
            branches.append((i, destination, raw[0]))
    if not branches:
        return
    proof = forced_positions(source, merged, {x for i, d, _ in branches for x in (i, d) if x < len(source)})
    for i, destination, count in branches:
        pos = proof[i]
        if pos is None:
            # A target edit may intentionally replace this instruction. A raw
            # token still present elsewhere cannot prove which copy it replaced.
            if source[i] in merged:
                raise NarrowConflict("AMBIGUOUS_BRANCH_ALIGNMENT", i)
            continue
        end = len(merged) if destination == len(source) else proof[destination]
        if end is None or end - pos - 1 != count:
            raise NarrowConflict("RELATIVE_BRANCH_RELOCATION_REQUIRED", {"instructionIndex": i, "mergedIndex": pos,
                                 "oldDestination": destination, "mergedDestination": end, "skipCount": count})


def merge_literal_init_appends(operation, current, catalog):
    """Merge a reviewed constructor tail, never arbitrary coincident inserts.

    Both original and target bodies must retain the complete exact source prefix.
    Tail calls are literal slot-zero, argument-zero Initialize Event instructions;
    the two disjoint event-ID sequences and target-first order are explicit.
    """
    import struct
    policy = operation["initializationAppendMerge"]
    before, after = operation.get("before"), operation.get("after")
    if (operation.get("operation", "").upper() != "PATCH" or operation.get("id") != 0
            or before is None or after is None or current is None
            or not (before["rest"] == after["rest"] == current["rest"])
            or not isinstance(policy, dict)
            or set(policy) != {"sourceEventIds", "targetEventIds", "order"}
            or policy["order"] != "TARGET_THEN_SOURCE" or (2000, 0) not in catalog[0]):
        raise NarrowConflict("INVALID_LITERAL_INITIALIZATION_APPEND_CONTRACT")
    source_ids, target_ids = policy["sourceEventIds"], policy["targetEventIds"]
    for ids in (source_ids, target_ids):
        if (not isinstance(ids, list) or not ids or
                any(type(i) is not int or not 0 < i < 2**31 for i in ids)
                or len(set(ids)) != len(ids)):
            raise NarrowConflict("INVALID_LITERAL_INITIALIZATION_ID_SEQUENCE")
    if set(source_ids) & set(target_ids):
        raise NarrowConflict("INITIALIZATION_EVENT_ID_OVERLAP")
    bnodes, anodes, tnodes = nodes(before), nodes(after), nodes(current)
    prefix_length = len(bnodes)
    if (not bnodes or anodes[:prefix_length] != bnodes or tnodes[:prefix_length] != bnodes):
        raise NarrowConflict("INITIALIZATION_EXACT_SOURCE_PREFIX_CHANGED")

    def literal_ids(sequence):
        result = []
        for node in sequence:
            ins = node["instruction"]
            raw = base64.b64decode(ins["args"], validate=True)
            if ((ins["bank"], ins["id"]) != (2000, 0) or ins["layer"] is not None
                    or node["parameters"] or len(raw) != 12):
                raise NarrowConflict("NON_LITERAL_INITIALIZATION_APPEND")
            slot, event_id, argument = struct.unpack("<iII", raw)
            if slot != 0 or argument != 0 or not 0 < event_id < 2**31:
                raise NarrowConflict("NON_LITERAL_INITIALIZATION_APPEND")
            result.append(event_id)
        return result

    if literal_ids(anodes[prefix_length:]) != source_ids:
        raise NarrowConflict("INITIALIZATION_SOURCE_SEQUENCE_CHANGED")
    current_ids = literal_ids(tnodes[prefix_length:])
    if current_ids not in (target_ids, target_ids + source_ids):
        raise NarrowConflict("INITIALIZATION_TARGET_SEQUENCE_CHANGED")
    selected = set(source_ids + target_ids)
    for node in bnodes:
        ins = node["instruction"]
        if (ins["bank"], ins["id"]) == (2000, 0):
            raw = base64.b64decode(ins["args"], validate=True)
            if len(raw) < 8:
                raise NarrowConflict("INVALID_EXISTING_INITIALIZATION_ARGUMENTS")
            if struct.unpack_from("<I", raw, 4)[0] in selected:
                raise NarrowConflict("INITIALIZATION_ALREADY_DEFINED_IN_SOURCE_PREFIX")
    merged = copy.deepcopy(tnodes if current_ids == target_ids + source_ids else tnodes + anodes[prefix_length:])
    guard_branches(anodes, merged, catalog)
    guard_branches(tnodes, merged, catalog)
    return from_nodes(0, current["rest"], merged), {
        "mode": "EXPLICIT_DISJOINT_LITERAL_INITIALIZATION_APPEND",
        "sourceEventIds": source_ids, "preservedTargetEventIds": target_ids,
        "prefixInstructionsPreserved": prefix_length, "order": "TARGET_THEN_SOURCE",
        "alreadyPresent": current_ids == target_ids + source_ids,
    }


def merge_event(operation, current, catalog):
    event_id, before, after = operation["id"], operation.get("before"), operation.get("after")
    for label, state in (("before", before), ("after", after), ("target", current)):
        if state is not None and state["id"] != event_id:
            raise NarrowConflict("EVENT_ID_MISMATCH", label)
        nodes(state)
    kind = operation["operation"].upper()
    if kind not in {"ADD", "PATCH", "REMOVE"} or (kind == "ADD" and before is not None) or (kind == "PATCH" and (before is None or after is None)) or (kind == "REMOVE" and after is not None):
        raise NarrowConflict("INVALID_EVENT_OPERATION_CONTRACT", kind)
    if "initializationAppendMerge" in operation:
        return merge_literal_init_appends(operation, current, catalog)
    if event_key(current) == event_key(after):
        return current, {"mode": "SAME_EVENT_REUSED"}
    if kind == "ADD":
        if current is not None:
            raise NarrowConflict("EVENT_ID_CONFLICT", event_id)
        return copy.deepcopy(after), {"mode": "ADD_EVENT"}
    if current is None:
        raise NarrowConflict("MISSING_EVENT", event_id)
    if kind == "REMOVE":
        if event_key(current) != event_key(before):
            raise NarrowConflict("EVENT_REMOVE_PRECONDITION_CONFLICT", event_id)
        return None, {"mode": "REMOVE_EVENT"}
    rest = current["rest"]
    if before["rest"] != after["rest"]:
        if rest not in (before["rest"], after["rest"]):
            raise NarrowConflict("EVENT_REST_BEHAVIOR_CONFLICT", {"before": before["rest"], "current": rest, "after": after["rest"]})
        rest = after["rest"]
    bnodes, anodes, tnodes = nodes(before), nodes(after), nodes(current)
    merged, proof = merge_sequences(bnodes, anodes, tnodes)
    if merged != anodes and merged != tnodes:
        guard_branches(anodes, merged, catalog)
        # Newly introduced target instructions retain their own branch contract.
        akeys = {canonical(n) for n in anodes}
        guard_branches(tnodes, merged, catalog, {i for i, n in enumerate(tnodes) if canonical(n) not in akeys})
    return from_nodes(event_id, rest, merged), proof


def run(job):
    catalog = branch_catalog(job["emedfPath"])
    states = {str(x["id"]): x for x in job["events"]}
    results, conflicts, resolutions = [], [], []
    applied = reused = 0
    for task in job["tasks"]:
        for operation in task["spec"]["events"]:
            event_id = str(operation["id"])
            current = states.get(event_id)
            try:
                desired, proof = merge_event(operation, current, catalog)
                same = event_key(current) == event_key(desired)
                if same:
                    reused += 1
                else:
                    applied += 1
                    if desired is None:
                        states.pop(event_id, None)
                    else:
                        states[event_id] = desired
                    results.append({"id": operation["id"], "state": desired})
                resolutions.append({"componentId": task["componentId"], "unit": "event/" + event_id, **proof})
            except (NarrowConflict, ValueError, KeyError, TypeError) as error:
                conflicts.append({"componentId": task["componentId"], "unit": "event/" + event_id,
                                  "reason": getattr(error, "reason", "INVALID_EVENT_SPEC"), "details": getattr(error, "details", str(error)),
                                  "conflictPolicy": "STOP_NARROW_SCOPE"})
    return {"applied": applied, "reused": reused, "conflicts": conflicts, "resolutions": resolutions, "changes": results}


if __name__ == "__main__":
    job = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8-sig"))
    result = run(job)
    Path(sys.argv[2]).write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
