"""Replace selected embedded media and layer finite native Play/Stop playback.

Uses the maintained v135 scoped codec, bank writer and runtime graph checker.
Configuration locks every input bank; donor waveforms remain byte identical.
No animation, gameplay parameter, network protocol or shared bus is edited.
"""
from __future__ import annotations

import argparse
import copy
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import subprocess
import sys

TOOL = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOL.parent / "EldenNR-ComponentReplay"))
from adapters.wwise_bank import (parse_bank, parse_hirc, build_hirc_payload,
                                build_didx_and_data, serialize_bank)
from wwise_runtime_graph import body, inspect_graph, links


def module(name, filename):
    spec = importlib.util.spec_from_file_location(name, TOOL / filename)
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


contracts = module("layer_media_contract", "Repair-WwiseEmbeddedSoundContract.py")
alignment = module("layer_bank_alignment", "Normalize-WwiseBankAlignment.py")


def load(path):
    return json.loads(Path(path).read_text(encoding="utf-8-sig"))


def save(path, value):
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_text(json.dumps(value, indent=2,
        default=lambda v: sorted(v) if isinstance(v, set) else str(v)) + "\n",
        encoding="utf-8")


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def native(path):
    value = str(Path(path).resolve())
    if sys.platform != "win32" and value.startswith("/mnt/"):
        return value[5].upper() + ":/" + value[7:]
    return value


def compose(config, output, report):
    c = load(config)
    target, codec, work = map(Path, (c["input"], c["codec"], c["work"]))
    output, report = Path(output), Path(report)
    if output.exists() or report.exists() or work.exists():
        raise ValueError("Output, report and codec work must be new")
    if sha(target) != c["inputSha256"]:
        raise ValueError("Target preimage changed")
    before = parse_bank(target)
    donor_banks = {}
    for key, record in c["donors"].items():
        if sha(record["path"]) != record["sha256"]:
            raise ValueError("Donor preimage changed: " + key)
        donor_banks[key] = parse_bank(Path(record["path"]))
    work.mkdir(parents=True)

    def run(command, source, destination):
        q = subprocess.run([str(codec), command, native(source), native(destination)],
                           capture_output=True, text=True, timeout=60)
        if q.returncode:
            raise ValueError(q.stdout + q.stderr)

    decoded = work / "target-runtime.json"
    run("dump-runtime", target, decoded)
    nodes = next(s["body"]["HIRC"]["objects"] for s in load(decoded)["sections"]
                 if "HIRC" in s["body"])
    original = {int(n["id"]["Hash"]): n for n in nodes}
    if set(original) != set(before.hirc):
        raise ValueError("Typed target identities differ from binary")
    index = copy.deepcopy(original)
    media = dict(before.wem)
    replacements, new_order, changed, consumers, layers = [], [], set(), [], []

    def donor_media(key, media_id):
        data = donor_banks[key].wem[int(media_id)]
        contract = contracts.media_contract(data)
        if contract["plugin"] != "VORBIS":
            raise ValueError("Only native embedded Vorbis is supported")
        return data, contract

    seen = set()
    for edit in c.get("replacements", []):
        mid = int(edit["targetMediaId"])
        if mid not in before.wem or mid in seen:
            raise ValueError("Replacement media missing or repeated")
        seen.add(mid)
        data, contract = donor_media(edit["donor"], edit["sourceMediaId"])
        sounds = []
        for i, node in index.items():
            kind, value = body(node)
            if kind != "Sound":
                continue
            source = value["bank_source_data"]
            info = source["media_information"]
            if int(info["source_id"]) != mid:
                continue
            if source["source_type"] != "Embedded" or source["plugin"] != "VORBIS":
                raise ValueError("Replacement consumer is not embedded Vorbis")
            if info["in_memory_media_size"] != len(before.wem[mid]):
                raise ValueError("Target Sound/media size is not self-consistent")
            info["in_memory_media_size"] = len(data)
            sounds.append(i)
            changed.add(i)
        if not sounds:
            raise ValueError("Replacement media has no typed Sound consumer")
        media[mid] = data
        replacements.append(dict(mediaId=mid, soundIds=sounds, donor=edit["donor"],
                                 previousSha256=hashlib.sha256(before.wem[mid]).hexdigest(),
                                 contract=contract))

    for layer in c.get("layers", []):
        fade_ms = layer.get("stopFadeMilliseconds")
        if fade_ms is not None and (type(fade_ms) is not int or not 0 <= fade_ms <= 60000):
            raise ValueError("Stop fade must be an integer from 0 to 60000 milliseconds")
        container, play_event, stop_event, play_action, stop_action = (
            int(layer[k]) for k in ("templateContainerId", "playEventId", "stopEventId",
                                    "playActionId", "stopActionId"))
        stop_triggers = layer.get("stopTriggerEventIds", [])
        if (not isinstance(stop_triggers, list)
                or any(type(i) is not int for i in stop_triggers)
                or len(set(stop_triggers)) != len(stop_triggers)
                or {play_event, stop_event} & set(stop_triggers)):
            raise ValueError("Additional Stop triggers must be distinct integer Event IDs")
        for event in stop_triggers:
            if event not in original or body(original[event])[0] != "Event":
                raise ValueError("Additional Stop trigger is not a native Event")
        mapping = {int(k): int(v) for k, v in layer["nodeMap"].items()}
        media_map = {int(k): int(v) for k, v in layer["mediaMap"].items()}
        kind, value = body(original[container])
        if kind != "RandomSequenceContainer" or value["loop_count"] != 1:
            raise ValueError("A finite native random container is required")
        children = value["children"]["items"]
        if set(mapping) != set(children) | {container, play_action, stop_action}:
            raise ValueError("Private map must cover exactly container, sounds and actions")
        if len(set(mapping.values())) != len(mapping) or set(mapping.values()) & set(index):
            raise ValueError("Private HIRC IDs duplicate or occupied")
        if len(set(media_map.values())) != len(media_map) or set(media_map.values()) & set(media):
            raise ValueError("Private media IDs duplicate or occupied")
        parent = int(value["node_base_params"]["direct_parent_id"])
        pk, pv = body(index[parent])
        if pk != "ActorMixer" or container not in pv["children"]["items"]:
            raise ValueError("Native parent membership missing")
        for event, action, role in ((play_event, play_action, "Play"),
                                    (stop_event, stop_action, "StopEO")):
            ek, ev = body(index[event]); ak, av = body(original[action])
            if ek != "Event" or ev["actions"].count(action) != 1 or ak != "Action":
                raise ValueError("Native event/action ownership differs")
            if av["is_bus"] or av["external_id"] != container or set(av["params"]) != {role}:
                raise ValueError("Native action role or target differs")
            if role == "StopEO" and av["params"][role]["except"]["count"]:
                raise ValueError("Stop exclusions need a separate adapter")
            if role == "Play":
                bank_id = struct.unpack_from("<I", before.chunks[0].payload, 4)[0]
                if av["params"][role]["bank_id"] != bank_id:
                    raise ValueError("Native Play references another bank")
            node = copy.deepcopy(original[action]); node["id"] = {"Hash": mapping[action]}
            action_value = body(node)[1]
            action_value["external_id"] = mapping[container]
            if role == "StopEO" and fade_ms is not None:
                if action_value["ranged_modifiers"]["count"]:
                    raise ValueError("Randomized Stop properties need a separate adapter")
                props = action_value["prop_bundle"]
                transitions = [p for p in props if "TransitionTime" in p]
                if len(transitions) > 1:
                    raise ValueError("Stop transition property is repeated")
                if transitions:
                    transitions[0]["TransitionTime"] = fade_ms
                else:
                    props.append({"TransitionTime": fade_ms})
            index[mapping[action]] = node
            ev["actions"].append(mapping[action]); ev["action_count"] = len(ev["actions"])
            changed.add(event)
        used_media = set()
        for child in children:
            node = copy.deepcopy(original[child]); sk, sv = body(node)
            if sk != "Sound" or sv["node_base_params"]["direct_parent_id"] != container:
                raise ValueError("Layer has a non-Sound child or wrong parent")
            if links(node) or any(p.get("Loop") == 0 for p in
                    sv["node_base_params"]["node_initial_params"]["prop_initial_values"]):
                raise ValueError("Only finite non-modulated Sound children are supported")
            source = sv["bank_source_data"]; info = source["media_information"]
            mid = int(info["source_id"])
            if source["source_type"] != "Embedded" or source["plugin"] != "VORBIS":
                raise ValueError("Layer template is not embedded Vorbis")
            data, _ = donor_media(layer["donor"], mid)
            info["source_id"] = media_map[mid]; info["in_memory_media_size"] = len(data)
            node["id"] = {"Hash": mapping[child]}
            sv["node_base_params"]["direct_parent_id"] = mapping[container]
            index[mapping[child]] = node; media[media_map[mid]] = data; used_media.add(mid)
        if used_media != set(media_map):
            raise ValueError("Layer media map contains unused entries")
        node = copy.deepcopy(original[container]); node["id"] = {"Hash": mapping[container]}
        cv = body(node)[1]
        cv["children"]["items"] = [mapping[i] for i in children]
        for item in cv["playlist"]["items"]:
            item["play_id"] = mapping[item["play_id"]]
        index[mapping[container]] = node
        pv["children"]["items"].append(mapping[container])
        pv["children"]["count"] = len(pv["children"]["items"]); changed.add(parent)
        for event in stop_triggers:
            ev = body(index[event])[1]
            if mapping[stop_action] in ev["actions"]:
                raise ValueError("Additional Stop trigger already owns this action")
            ev["actions"].append(mapping[stop_action])
            ev["action_count"] = len(ev["actions"])
            changed.add(event)
        new_order.extend([mapping[i] for i in children] +
                         [mapping[container], mapping[play_action], mapping[stop_action]])
        consumers.append(dict(playEventId=play_event, stopEventId=stop_event, requiresStop=True))
        layers.append(dict(nodeMap=mapping, mediaMap=media_map,
                           playEventId=play_event, stopEventId=stop_event,
                           stopFadeMilliseconds=fade_ms,
                           stopTriggerEventIds=stop_triggers))

    graph = inspect_graph(index, changed | set(new_order), consumers)
    if graph["errors"]:
        raise ValueError("Invalid runtime graph: " + str(graph["errors"]))
    order = new_order + before.hirc_order
    positions = {i: p for p, i in enumerate(order)}
    if any(positions[a] >= positions[b] for a, b in graph["dependencies"]):
        raise ValueError("Layer would require changing native node order")
    objects = dict(before.hirc)
    for i in sorted(changed | set(new_order)):
        raw_path, json_path = work / (str(i) + ".node"), work / (str(i) + ".json")
        if i in original:
            pre_json, pre_encoded = work / (str(i) + ".pre.json"), work / (str(i) + ".pre.node")
            save(pre_json, original[i]); run("encode-node", pre_json, pre_encoded)
            if pre_encoded.read_bytes() != before.hirc[i].raw:
                raise ValueError("Selected original typed inverse differs")
        save(json_path, index[i]); run("encode-node", json_path, raw_path)
        checked_json = work / (str(i) + ".readback.json")
        run("decode-node", raw_path, checked_json)
        checked = load(checked_json); expected = copy.deepcopy(index[i])
        expected["size"] = checked["size"]
        if checked != expected:
            raise ValueError("Written selected node changed undeclared fields")
        objects[i] = parse_hirc(struct.pack("<I", 1) + raw_path.read_bytes())[1][i]
    retained = {i: w for i, w in before.wem.items() if media[i] == w}
    retained_order = [i for i in before.didx_order if i in retained]
    didx, data = build_didx_and_data(sorted(media), media, before.data_payload,
                                   retained_order, retained)
    packed = work / "layered-unpadded.bnk"
    packed.write_bytes(serialize_bank(before, build_hirc_payload(order, objects), didx, data))
    alignment.run(packed, output, work / "alignment.json")
    after = parse_bank(output)
    if after.wem != media or after.hirc != objects or after.hirc_order != order:
        raise ValueError("Serialized bank differs from intended nodes or media")
    if any(after.hirc[i].raw != n.raw for i, n in before.hirc.items() if i not in changed):
        raise ValueError("Unselected native HIRC changed")
    if [i for i in after.hirc_order if i in before.hirc] != before.hirc_order:
        raise ValueError("Native relative HIRC order changed")
    excluded = {b"BKHD", b"HIRC", b"DIDX", b"DATA"}
    if [(x.tag, x.payload) for x in before.chunks if x.tag not in excluded] != [
            (x.tag, x.payload) for x in after.chunks if x.tag not in excluded]:
        raise ValueError("Unselected bank metadata changed")
    if sha(target) != c["inputSha256"] or any(sha(v["path"]) != v["sha256"]
                                              for v in c["donors"].values()):
        raise ValueError("Input changed during composition")
    fresh = work / "final-runtime.json"; run("dump-runtime", output, fresh)
    fresh_nodes = next(s["body"]["HIRC"]["objects"] for s in load(fresh)["sections"]
                       if "HIRC" in s["body"])
    fresh_index = {n["id"]["Hash"]: n for n in fresh_nodes}
    if any(fresh_index[i]["body"] != n["body"] for i, n in index.items()):
        raise ValueError("Full typed bank readback differs")
    checked_graph = inspect_graph(fresh_index, changed | set(new_order), consumers)
    if checked_graph["errors"]:
        raise ValueError("Serialized graph/lifecycle invalid")
    result = dict(status="PASS_TYPED_EMBEDDED_MEDIA_LAYERS", inputSha256=sha(target),
                  outputSha256=sha(output), replacements=replacements, layers=layers,
                  changedNativeNodes=sorted(changed), addedNodes=len(new_order),
                  addedMedia=len(media) - len(before.wem), unchangedNativeHirc=len(before.hirc) - len(changed),
                  unchangedNativeMedia=len(retained), nativeHircOrderPreserved=True,
                  allDonorWaveformsByteExact=True, allSelectedTypedInversesExact=True,
                  serializedGraph=checked_graph, gameplayVerified=False)
    save(report, result)
    print("PASS", len(replacements), "media replacements;", len(new_order), "private nodes")
    return result


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--config", required=True); p.add_argument("--output", required=True)
    p.add_argument("--report", required=True)
    a = p.parse_args(); compose(a.config, a.output, a.report)


if __name__ == "__main__":
    main()
