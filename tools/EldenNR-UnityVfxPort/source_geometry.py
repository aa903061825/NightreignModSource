"""Export exact inline, uncompressed float32 Unity effect geometry.

Recipe pins original raw/typetree/decoded files. Native vertex/index bytes are
decoded independently, checked against the installed decoder's float32 bits,
written as explicit JSON arrays, then read back and checked against source bits.
Absent source attributes remain null. No bone, color or animation is invented.
"""
from __future__ import annotations

import argparse
import base64
import hashlib
import json
import math
from pathlib import Path
import struct


ATTRIBUTES = [(0, "vertices", "m_Vertices"), (1, "normals", "m_Normals"),
              (2, "tangents", "m_Tangents"), (3, "colors", "m_Colors")]
ATTRIBUTES += [(4+i, f"uv{i}", f"m_UV{i}") for i in range(8)]


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def read_json(path):
    return json.loads(Path(path).read_text(encoding="utf-8-sig"))


def write_json(path, value):
    Path(path).write_text(json.dumps(value, ensure_ascii=False, indent=2, allow_nan=False), encoding="utf-8")


def f32_bytes(flat):
    return struct.pack("<"+"f"*len(flat), *flat)


def export_mesh(entry, output):
    pins = entry["sourcePins"]
    for pin in pins.values():
        if sha(pin["path"]) != pin["sha256"]:
            raise ValueError("Stale input: " + pin["path"])
    fields = read_json(pins["fields"]["path"])
    decoded = read_json(pins["decoded"]["path"])
    vertex = fields["m_VertexData"]
    count = vertex["m_VertexCount"]
    if count <= 0 or decoded["m_VertexCount"] != count:
        raise ValueError("Vertex-count disagreement")
    if fields["m_StreamData"]["size"]:
        raise ValueError("Streamed vertex buffers require original stream loader")
    if fields["m_MeshCompression"] or any(v.get("m_NumItems", 0) for v in fields["m_CompressedMesh"].values() if isinstance(v, dict)):
        raise ValueError("Compressed mesh not supported by this inline exporter")
    if decoded.get("m_Skin") or fields["m_BindPose"] or fields["m_BoneNameHashes"] or fields["m_VariableBoneCountWeights"]["m_Data"]:
        raise ValueError("This exporter supports proven non-skinned effect meshes")
    if any(fields["m_Shapes"].values()):
        raise ValueError("Blendshape geometry requires an explicit conversion")
    channels = vertex["m_Channels"]
    active = [ch for ch in channels if ch["dimension"] & 15]
    if any(ch["stream"] != 0 or ch["format"] != 0 for ch in active):
        raise ValueError("Only single-stream float32 attributes are supported")
    if any(ch["dimension"] & 15 for ch in channels[12:]):
        raise ValueError("Unexpected active skin channels")
    stride = max(ch["offset"] + (ch["dimension"] & 15)*4 for ch in active)
    buffer = base64.b64decode(vertex["m_DataSize"], validate=True)
    if len(buffer) != count*stride:
        raise ValueError("Native vertex buffer size disagrees with channel stride")
    result = {"schema": "UnityVfxPort.SourceGeometry.v1", "identity": entry["identity"],
              "name": fields["m_Name"], "vertexCount": count, "sourcePins": pins,
              "sourceCoordinateContract": "Exact Unity mesh local coordinates and original winding; no axis/unit transform.",
              "sourceVertexStride": stride, "sourceVertexChannels": channels, "skin": None,
              "boneMetadata": {key: fields[key] for key in ("m_BindPose", "m_BoneNameHashes", "m_RootBoneNameHash", "m_BonesAABB", "m_VariableBoneCountWeights")},
              "blendshapeMetadata": fields["m_Shapes"], "subMeshes": fields["m_SubMeshes"],
              "localAABB": fields["m_LocalAABB"], "consumers": entry.get("consumers", [])}
    source_attr_bytes = {}
    for index, name, original in ATTRIBUTES:
        channel = channels[index]
        dim = channel["dimension"] & 15
        array = decoded.get(original)
        if not dim:
            if array:
                raise ValueError("Decoded array exists for absent native channel: " + name)
            result[name] = None
            continue
        values = [list(struct.unpack_from("<"+"f"*dim, buffer, i*stride+channel["offset"])) for i in range(count)]
        flat = [value for row in values for value in row]
        if not all(math.isfinite(value) for value in flat):
            raise ValueError("Non-finite source vertex attribute: " + name)
        source_bytes = f32_bytes(flat)
        if not array or len(array) != len(flat) or f32_bytes(array) != source_bytes:
            raise ValueError("Native/decoder float32-bit disagreement: " + name)
        source_attr_bytes[name] = source_bytes
        result[name] = values
    raw_index = bytes(fields["m_IndexBuffer"])
    index_format = fields["m_IndexFormat"]
    if index_format not in (0, 1):
        raise ValueError("Unknown source index format")
    index_size = 2 if index_format == 0 else 4
    if len(raw_index) % index_size:
        raise ValueError("Misaligned source index bytes")
    indices = list(struct.unpack("<"+("H" if index_format == 0 else "I")*(len(raw_index)//index_size), raw_index))
    if indices != decoded["m_Indices"]:
        raise ValueError("Native/decoder index disagreement")
    triangles = []
    covered = set()
    for sub in fields["m_SubMeshes"]:
        if sub["topology"] != 0 or sub["firstByte"] % index_size or sub["indexCount"] % 3:
            raise ValueError("Only triangle submeshes are supported")
        start = sub["firstByte"] // index_size
        stop = start + sub["indexCount"]
        if stop > len(indices) or any(i in covered for i in range(start, stop)):
            raise ValueError("Overlapping or overflowing submesh index ranges")
        covered.update(range(start, stop))
        actual = [value+sub["baseVertex"] for value in indices[start:stop]]
        if any(value < 0 or value >= count for value in actual):
            raise ValueError("Submesh index outside actual vertex range")
        triangles.extend([actual[i:i+3] for i in range(0, len(actual), 3)])
    if len(covered) != len(indices):
        raise ValueError("Submeshes do not cover the complete native index buffer")
    result.update(indices=indices, indexFormat=index_format, triangles=triangles)
    target = output / entry["identity"]["cab"] / (entry["identity"]["id"]+".json")
    target.parent.mkdir(parents=True, exist_ok=True)
    write_json(target, result)
    reloaded = read_json(target)
    for name, source_bytes in source_attr_bytes.items():
        if f32_bytes([value for row in reloaded[name] for value in row]) != source_bytes:
            raise ValueError("Output float32-bit readback failed: " + name)
    for _, name, _ in ATTRIBUTES:
        if name not in source_attr_bytes and reloaded[name] is not None:
            raise ValueError("Output fabricated absent source attribute: " + name)
    if reloaded["indices"] != indices or reloaded["triangles"] != triangles or reloaded["boneMetadata"] != result["boneMetadata"]:
        raise ValueError("Output index/bone readback failed")
    for pin in pins.values():
        if sha(pin["path"]) != pin["sha256"]:
            raise ValueError("Source changed during export: " + pin["path"])
    return {"identity": entry["identity"], "name": result["name"], "path": str(target), "sha256": sha(target),
            "vertexCount": count, "indexCount": len(indices), "triangleCount": len(triangles),
            "attributes": list(source_attr_bytes), "absentAttributes": [name for _,name,_ in ATTRIBUTES if name not in source_attr_bytes],
            "skinned": False, "blendshapes": False, "consumers": result["consumers"],
            "validation": "PASS", "nativeDecoderFloat32BitsEqual": True, "nativeIndicesEqual": True,
            "writtenFloat32BitsEqual": True, "sourcePinsUnchanged": True}


def run(recipe_path):
    recipe = read_json(recipe_path)
    if recipe.get("schema") != "UnityVfxPort.SourceGeometryRecipe.v1":
        raise ValueError("Unknown recipe")
    output = Path(recipe["output"]).resolve()
    if output.exists():
        raise FileExistsError("Choose fresh output")
    identities = [(row["identity"]["cab"], row["identity"]["id"]) for row in recipe["meshes"]]
    if len(identities) != len(set(identities)):
        raise ValueError("Duplicate mesh identity")
    output.mkdir(parents=True)
    rows = [export_mesh(entry, output) for entry in recipe["meshes"]]
    report = {"schema": "UnityVfxPort.SourceGeometryManifest.v1", "status": "PASS", "meshes": rows,
              "scope": "Exact source mesh-local geometry; native target conversion and particle simulation remain separate."}
    write_json(output / "manifest.json", report)
    print(json.dumps({"status": "PASS", "meshes": len(rows), "vertices": sum(r["vertexCount"] for r in rows),
                      "triangles": sum(r["triangleCount"] for r in rows), "output": str(output)}, ensure_ascii=False))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("recipe", help="UnityVfxPort.SourceGeometryRecipe.v1 recipe")
    run(parser.parse_args().recipe)
