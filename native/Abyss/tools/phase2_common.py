"""Strict local PARAM inputs shared by phase-2 generation and independent byte audits."""
from __future__ import annotations
from pathlib import Path
import hashlib
import json
import struct
import xml.etree.ElementTree as ET
from prepare_inputs import layout, Param, TYPES

from local_inputs import DEFS

def read_json(path: Path):
    return json.loads(path.read_text(encoding="utf-8-sig"))

def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()

def save_json(path: Path, value) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2, allow_nan=False), encoding="utf-8")

class Inputs:
    def __init__(self, raw: Path):
        self.raw = Path(raw)
        self.manifest = read_json(self.raw / "manifest.json")
        if self.manifest.get("status") != "PASS":
            raise ValueError("Raw export did not pass")
        defs = DEFS
        xmls = {ET.parse(p).getroot().findtext("ParamType"): p for p in defs.glob("*.xml")}
        self.schemas, self.params, self.names = {}, {}, {}
        for table in self.manifest["tables"]:
            name = table["name"]
            schema = layout(xmls[table["type"]], int(self.manifest["regulationVersion"]))
            source = self.raw / (name + ".param")
            if sha256(source) != table["sha256"]:
                raise ValueError("Raw member hash changed: " + name)
            if schema["rowSize"] != table["rowSize"]:
                raise ValueError("XML and physical row size differ: " + name)
            self.schemas[name] = schema
            self.params[name] = Param(source, schema)
            self.names[name] = {int(r["id"]): r.get("name") or "" for r in read_json(self.raw/(name+".names.json"))}

    def value(self, table: str, row: int, field: str, occurrence: int = 0):
        param = self.params[table]
        offsets = param.duplicates.get(row, [param.rows[row]])
        definition = self.schemas[table]["fields"][field]
        value = struct.unpack_from("<" + TYPES[definition["type"]][0], param.data,
                                   offsets[occurrence] + definition["offset"])[0]
        if definition.get("bits"):
            value = (int(value) >> definition["bitOffset"]) & ((1 << definition["bits"]) - 1)
        return value

    def row_bytes(self, table: str, row: int, occurrence: int = 0) -> bytes:
        param = self.params[table]
        offset = param.duplicates.get(row, [param.rows[row]])[occurrence]
        return param.data[offset:offset+self.schemas[table]["rowSize"]]

    def fields(self, table: str, row: int, names, occurrence: int = 0) -> dict:
        return {name: self.value(table, row, name, occurrence) for name in names}
