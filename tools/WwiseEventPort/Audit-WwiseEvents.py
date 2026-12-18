#!/usr/bin/env python3
"""Read-only event-presence audit for one or more Wwise BNK files."""

import argparse
import hashlib
import json
import struct
from pathlib import Path


def fnv1(text: str) -> int:
    value = 2166136261
    for byte in text.lower().encode("utf-8"):
        value = ((value * 16777619) & 0xFFFFFFFF) ^ byte
    return value


def read_events(path: Path) -> set[int]:
    data = path.read_bytes()
    offset = 0
    events: set[int] = set()
    while offset + 8 <= len(data):
        tag = data[offset : offset + 4]
        size = struct.unpack_from("<I", data, offset + 4)[0]
        payload_start = offset + 8
        payload_end = payload_start + size
        if payload_end > len(data):
            raise ValueError(f"Chunk {tag!r} exceeds {path}")
        if tag == b"HIRC":
            count = struct.unpack_from("<I", data, payload_start)[0]
            cursor = payload_start + 4
            for _ in range(count):
                object_type = data[cursor]
                object_size = struct.unpack_from("<I", data, cursor + 1)[0]
                object_start = cursor + 5
                object_end = object_start + object_size
                if object_end > payload_end or object_size < 4:
                    raise ValueError(f"Invalid HIRC object in {path}")
                if object_type == 4:
                    events.add(struct.unpack_from("<I", data, object_start)[0])
                cursor = object_end
            if cursor != payload_end:
                raise ValueError(f"HIRC did not end exactly in {path}: {cursor} != {payload_end}")
        offset = payload_end
    return events


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest().upper()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--bank", action="append", required=True, help="label=path")
    parser.add_argument("--sound-id", action="append", type=int, required=True)
    parser.add_argument("--output", required=True)
    args = parser.parse_args()

    banks = {}
    for definition in args.bank:
        label, raw_path = definition.split("=", 1)
        path = Path(raw_path).resolve()
        events = read_events(path)
        banks[label] = {
            "path": str(path),
            "sha256": sha256(path),
            "eventCount": len(events),
            "events": events,
        }

    results = []
    for sound_id in sorted(set(args.sound_id)):
        event_name = f"Play_s{sound_id:09d}"
        event_id = fnv1(event_name)
        results.append(
            {
                "soundId": sound_id,
                "eventName": event_name,
                "eventShortId": event_id,
                "present": {label: event_id in info["events"] for label, info in banks.items()},
            }
        )

    report = {
        "schema": "EldenNR.WwiseEventAvailability.v1",
        "bankEvidence": {
            label: {key: value for key, value in info.items() if key != "events"}
            for label, info in banks.items()
        },
        "eventNameRule": "Play_s + nine-digit sound ID; Wwise FNV-1 32-bit lowercase ShortID",
        "results": results,
    }
    output = Path(args.output).resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    print(f"PASS|Banks={len(banks)}|Sounds={len(results)}|Report={output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
