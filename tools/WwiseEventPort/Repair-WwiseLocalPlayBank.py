"""Correct declared direct Play Actions for playback nodes embedded in this bank.

Only the typed Play.bank_id field is changed. No identities are allocated and
external playback references are rejected. Every source node must encode back
to its exact original bytes before editing; full bank readback and inverse bytes
guard all media, ordering, metadata, and unselected HIRC objects.
"""
from __future__ import annotations
import argparse
import copy
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys

TOOL = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOL.parent / "EldenNR-ComponentReplay"))
from adapters.wwise_bank import parse_bank, parse_hirc, build_hirc_payload, serialize_bank
from wwise_runtime_graph import body, inspect_graph


def read(path):
    return json.loads(Path(path).read_text(encoding="utf-8-sig"))


def save(path, value):
    Path(path).write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def repair(config, output, report):
    c = read(config)
    if set(c) != {"input", "inputSha256", "codec", "work", "actions"}:
        raise ValueError("Unknown or missing configuration field")
    source, codec, work = (Path(c[k]).resolve() for k in ("input", "codec", "work"))
    output, report = Path(output).resolve(), Path(report).resolve()
    if len({source, output, report, work}) != 4:
        raise ValueError("Input, output, report and work must be distinct")
    if any(p.exists() for p in (output, report, work)):
        raise ValueError("Output, report and codec work must be new")
    raw = source.read_bytes()
    if digest(raw) != c["inputSha256"]:
        raise ValueError("Input SHA256 changed")
    if not isinstance(c["actions"], list) or not c["actions"]:
        raise ValueError("Explicit nonempty Action declarations required")
    declarations = {}
    for a in c["actions"]:
        if set(a) != {"id", "expectedBankId", "expectedTargetId"}:
            raise ValueError("Invalid Action declaration")
        if any(type(a[k]) is not int or not 0 <= a[k] <= 0xffffffff for k in a):
            raise ValueError("Action selectors must be uint32 integers")
        if a["id"] in declarations:
            raise ValueError("Repeated Action selector")
        declarations[a["id"]] = a
    bank = parse_bank(source)
    headers = [chunk for chunk in bank.chunks if chunk.tag == b"BKHD"]
    if len(headers) != 1 or len(headers[0].payload) < 8:
        raise ValueError("Exactly one valid BKHD required")
    version, bank_id = struct.unpack_from("<II", headers[0].payload)
    if version != 135:
        raise ValueError("Only measured bank version 135 is supported")
    work.mkdir(parents=True)

    def run(command, inp, out):
        p = subprocess.run([str(codec), command, str(inp), str(out)],
                           capture_output=True, timeout=60)
        if p.returncode:
            raise ValueError(p.stdout.decode(errors="replace") + p.stderr.decode(errors="replace"))

    decoded = work / "before.json"
    run("dump-runtime", source, decoded)

    def index(doc):
        sections = [s["body"]["HIRC"] for s in doc["sections"] if "HIRC" in s["body"]]
        if len(sections) != 1:
            raise ValueError("Exactly one typed HIRC required")
        nodes = sections[0]["objects"]
        result = {n["id"]["Hash"]: n for n in nodes}
        if len(nodes) != len(result):
            raise ValueError("Duplicate typed HIRC identity")
        return result

    original = index(read(decoded))
    if set(original) != set(bank.hirc):
        raise ValueError("Typed and native identities differ")
    desired = copy.deepcopy(original)
    for aid, a in declarations.items():
        if aid not in original or body(original[aid])[0] != "Action":
            raise ValueError("Selected identity is not an Action")
        value = body(original[aid])[1]
        if (value["action_type"] != 0x0403 or value["is_bus"] != 0
                or set(value["params"]) != {"Play"}):
            raise ValueError("Only direct object Play Actions are supported")
        if value["external_id"] != a["expectedTargetId"]:
            raise ValueError("Playback target preimage differs")
        if (value["params"]["Play"]["bank_id"] != a["expectedBankId"]
                or a["expectedBankId"] == bank_id):
            raise ValueError("Play bank preimage differs or is already correct")
        if value["external_id"] not in original or body(original[value["external_id"]])[0] not in {
                "Sound", "RandomSequenceContainer", "SwitchContainer", "LayerContainer"}:
            raise ValueError("Playback target must be embedded in this bank")
        body(desired[aid])[1]["params"]["Play"]["bank_id"] = bank_id
    graph = inspect_graph(desired, set(declarations))
    if graph["errors"]:
        raise ValueError("Invalid selected playback graph: " + str(graph["errors"]))
    replacements = dict(bank.hirc)
    for aid in declarations:
        for label, node in (("original", original[aid]), ("corrected", desired[aid])):
            node_json, node_raw = work / f"{aid}-{label}.json", work / f"{aid}-{label}.bin"
            save(node_json, node)
            run("encode-node", node_json, node_raw)
            encoded = node_raw.read_bytes()
            if label == "original":
                if encoded != bank.hirc[aid].raw:
                    raise ValueError("Source typed node does not exactly reproduce native storage")
            else:
                _, parsed = parse_hirc(struct.pack("<I", 1) + encoded)
                if set(parsed) != {aid}:
                    raise ValueError("Encoded Action identity changed")
                replacements[aid] = parsed[aid]
    didx = next(chunk.payload for chunk in bank.chunks if chunk.tag == b"DIDX")
    candidate = serialize_bank(bank, build_hirc_payload(bank.hirc_order, replacements), didx, bank.data_payload)
    pending = work / "candidate.bnk"
    pending.write_bytes(candidate)
    fresh = parse_bank(pending)
    fresh_json = work / "after.json"
    run("dump-runtime", pending, fresh_json)
    if index(read(fresh_json)) != desired:
        raise ValueError("Full typed disk readback differs from the declared bank-ID changes")
    if fresh.hirc_order != bank.hirc_order or fresh.didx_order != bank.didx_order or fresh.wem != bank.wem:
        raise ValueError("Ordering or waveform changed")
    if [(c.tag, c.payload) for c in fresh.chunks if c.tag != b"HIRC"] != [
            (c.tag, c.payload) for c in bank.chunks if c.tag != b"HIRC"]:
        raise ValueError("Unselected bank chunk changed")
    if any(fresh.hirc[i].raw != bank.hirc[i].raw for i in bank.hirc if i not in declarations):
        raise ValueError("Unselected HIRC changed")
    inverse = dict(fresh.hirc)
    inverse.update({i: bank.hirc[i] for i in declarations})
    restored = serialize_bank(fresh, build_hirc_payload(fresh.hirc_order, inverse), didx, fresh.data_payload)
    if restored != raw or source.read_bytes() != raw:
        raise ValueError("Inverse bytes or immutable source identity differs")
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open("xb") as f:
        f.write(candidate)
    report.parent.mkdir(parents=True, exist_ok=True)
    save(report, {"schema": "EldenNR.WwiseLocalPlayBankRepair.v1", "status": "PASS",
        "input": str(source), "inputSha256": digest(raw), "output": str(output),
        "outputSha256": digest(candidate), "owningBankId": bank_id,
        "correctedActionCount": len(declarations), "actions": c["actions"],
        "changedByteCount": sum(a != b for a, b in zip(raw, candidate)),
        "sourceNodeEncodeInverse": True, "fullTypedReadback": True,
        "unselectedHircExact": True, "allMediaExact": True, "allNonHircChunksExact": True,
        "orderExact": True, "fullInverseBytesExact": True,
        "selectedPlaybackGraphErrors": [], "gameplayVerified": False})
    print(f"LOCAL_PLAY_BANK_PASS actions={len(declarations)} owning_bank={bank_id}; all media/other nodes exact")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--config", required=True)
    p.add_argument("--output", required=True)
    p.add_argument("--report", required=True)
    args = p.parse_args()
    repair(args.config, args.output, args.report)
