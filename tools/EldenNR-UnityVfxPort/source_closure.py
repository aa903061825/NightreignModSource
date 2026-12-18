"""Locate exact Azur Promilia serialized-file candidates in the original package.

Only reads source files. A CAB text hit is a candidate, never ownership proof.
The extracted UnityFS range must match one current manifest record in size,
physical-file size, offset and CRC, then pass a byte-identical readback.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import mmap
from pathlib import Path
import struct
import zlib


def sha_bytes(data):
    return hashlib.sha256(data).hexdigest()


def read_json(path):
    return json.loads(Path(path).read_text(encoding="utf-8-sig"))


def write_json(path, value):
    Path(path).write_text(json.dumps(value, ensure_ascii=False, indent=2), encoding="utf-8")


def manifest_records(path):
    """Current build's verified v5 manifest layout; reject other layouts."""
    data = Path(path).read_bytes()
    if len(data) != 64485989 or data[:11] != b"OOY\x00\x05\x002.3.1":
        raise ValueError("Unsupported manifest layout; this reader supports build 1938420 v5")
    cursor = 39416013
    records = []
    for i in range(270174):
        length = struct.unpack_from("<H", data, cursor)[0]
        cursor += 2
        name = data[cursor:cursor + length].decode("utf-8")
        cursor += length
        pos = 11795585 + i * 56
        size, crc, name_id = struct.unpack_from("<QII", data, pos)
        physical, offset = struct.unpack_from("<IQ", data, pos + 32)
        if name_id != i:
            raise ValueError("Manifest name index disagreement")
        physical_size = struct.unpack_from("<Q", data, 39071225 + physical * 48 + 32)[0]
        records.append(dict(id=i, name=name, size=size, crc=crc, physical=physical,
                            physical_size=physical_size, offset=offset))
    if cursor != len(data):
        raise ValueError("Manifest names did not consume the exact file")
    return records, {"path": str(Path(path).resolve()), "sha256": sha_bytes(data),
                     "bytes": len(data), "record_count": len(records),
                     "layout": "AzurPromiliaCBT2 build1938420 OOY v5 / 2.3.1"}


def unityfs_size(data, offset):
    if data[offset:offset+8] != b"UnityFS\x00":
        raise ValueError("Not a UnityFS header")
    cursor = offset + 12  # signature, big-endian format version
    for _ in range(2):
        end = data.find(b"\x00", cursor, min(cursor + 128, len(data)))
        if end < 0:
            raise ValueError("Unterminated UnityFS version string")
        cursor = end + 1
    return struct.unpack_from(">Q", data, cursor)[0]


def locate(recipe_path):
    recipe = read_json(recipe_path)
    if recipe.get("schema") != "UnityVfxPort.SourceClosure.v1":
        raise ValueError("Unknown recipe schema")
    output = Path(recipe["output"]).resolve()
    if output.exists():
        raise FileExistsError("Choose fresh output")
    root = Path(recipe["packageRoot"]).resolve()
    records, manifest_pin = manifest_records(recipe["manifest"])
    by_range = {}
    for record in records:
        by_range.setdefault((record["offset"], record["size"], record["physical_size"]), []).append(record)
    candidates = {}
    hits = []
    for leaf in recipe["candidateFiles"]:
        source = (root / leaf).resolve()
        if source.parent != root or source.suffix != ".r":
            raise ValueError("Candidate must be a leaf .r file in the package root")
        physical_size = source.stat().st_size
        with source.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as data:
            for cab in recipe["cabs"]:
                token = cab.encode("ascii")
                cursor = 0
                while True:
                    hit = data.find(token, cursor)
                    if hit < 0:
                        break
                    cursor = hit + len(token)
                    offset = data.rfind(b"UnityFS\x00", 0, hit)
                    entry = {"source": str(source), "cab": cab, "hit": hit, "bundle_offset": offset}
                    hits.append(entry)
                    if offset < 0:
                        entry["status"] = "NO_PRECEDING_UNITYFS"
                        continue
                    size = unityfs_size(data, offset)
                    entry.update(bundle_size=size, relative_hit=hit-offset)
                    matches = by_range.get((offset, size, physical_size), [])
                    if hit >= offset+size or offset+size > physical_size or not matches:
                        entry["status"] = "NO_CURRENT_MANIFEST_RANGE"
                        continue
                    region = data[offset:offset+size]
                    crc = zlib.crc32(region) & 0xffffffff
                    matches = [r for r in matches if r["crc"] == crc]
                    if len(matches) != 1:
                        entry.update(status="CRC_OR_UNIQUE_RECORD_FAILED", actual_crc=crc,
                                     record_matches=[r["id"] for r in matches])
                        continue
                    record = matches[0]
                    entry.update(status="MANIFEST_RANGE_CRC_VALIDATED", record_id=record["id"])
                    key = (str(source), offset)
                    if key not in candidates:
                        candidates[key] = {**record, "source": str(source), "sha256": sha_bytes(region), "hits": []}
                    candidates[key]["hits"].append({"cab": cab, "hit": hit, "relative_hit": hit-offset})
    if not candidates:
        raise ValueError("No validated bundle candidate")
    output.mkdir(parents=True)
    bundle_output = output / "bundles"
    bundle_output.mkdir()
    selected = []
    for record in sorted(candidates.values(), key=lambda r: (r["size"], r["id"])):
        source = Path(record["source"])
        with source.open("rb") as stream:
            stream.seek(record["offset"])
            raw = stream.read(record["size"])
        if len(raw) != record["size"] or sha_bytes(raw) != record["sha256"] or zlib.crc32(raw) & 0xffffffff != record["crc"]:
            raise ValueError("Source range changed during selection")
        target = bundle_output / f"{record['id']}.bundle"
        if target.exists():
            raise ValueError("Two physical ranges resolve to the same manifest record")
        target.write_bytes(raw)
        reloaded = target.read_bytes()
        if reloaded != raw:
            raise ValueError("Written bundle differs from source bytes")
        record.update(output=str(target), byte_equal_readback=True,
                      ownership="CANDIDATE_ONLY_REQUIRES_SERIALIZED_OBJECT_PARSE")
        selected.append(record)
    receipt = {"schema": "UnityVfxPort.SourceClosure.Receipt.v1", "status": "PASS",
               "manifest": manifest_pin, "sourcePackageRoot": str(root),
               "selected": selected, "hits": hits,
               "scope": "Exact current manifest ranges; CAB text is not proof of object ownership."}
    write_json(output / "selection.json", selected)
    write_json(output / "receipt.json", receipt)
    print(json.dumps({"status": "PASS", "bundles": len(selected), "bytes": sum(r["size"] for r in selected),
                      "output": str(output), "candidates": [{"id": r["id"], "name": r["name"], "size": r["size"],
                      "hits": r["hits"]} for r in selected]}, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("recipe", help="UnityVfxPort.SourceClosure.v1 recipe")
    args = parser.parse_args()
    locate(args.recipe)
