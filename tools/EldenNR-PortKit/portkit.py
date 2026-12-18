#!/usr/bin/env python3
"""EldenNR-PortKit: shared source->draft analysis and mechanical checks for ER/ERR -> NR ports.

Commands
  schema        Build per-game reference schemas from WitchyBND Paramdex Meta.
  closure       Walk every PARAM reference from source roots; classify each row against the NR target.
  idmap-init    Write an ID-map skeleton (native-same rows pre-filled, private rows left for Reserve).
  check         Mechanical candidate checklist (leaks, dangling refs, costs, acquisition, icons, text,
                weapon NR adaptation, donor diff).
  design-sheet  One-page design questions with proposed defaults, generated from a closure.
  sync-diff     Full weapon closure differences and evidence-backed category synchronization design.
  idmap-recover Recover older port mappings from registered components and verified identities.
  assets        ER-format leftovers in new/changed animations (compendium) and weapon models (material/layout).

All commands are read-only toward game data; outputs go to the path given by --out (use the task Work).
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import statistics
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from collections import defaultdict
from pathlib import Path

TOOL = Path(__file__).resolve().parent
PROJECT = TOOL.parent.parent
CONFIG = json.loads((TOOL / "portkit.config.json").read_text(encoding="utf-8"))
RULES = json.loads((TOOL / "rules.json").read_text(encoding="utf-8"))
SENTINELS = set(RULES["sentinels"])


def proj(p: str) -> Path:
    q = Path(p)
    return q if q.is_absolute() else PROJECT / q


def load_json(p) -> dict:
    return json.loads(Path(p).read_text(encoding="utf-8-sig"))


def write_json(p, data) -> None:
    p = Path(p)
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(json.dumps(data, ensure_ascii=False, indent=1), encoding="utf-8")


# ---------------------------------------------------------------------------
# Local game inputs can be overridden per invocation.
def default_source_regulation() -> str:
    return str(Path(os.environ.get("WEAPONPORT_SOURCE_ROOT", PROJECT / "inputs/err")) / "regulation.bin")


def default_target_overlay() -> Path:
    return Path(os.environ.get("NR_OVERLAY", PROJECT / "inputs/overlay"))


def default_target_regulation() -> str:
    return str(default_target_overlay() / "regulation.bin")


# ---------------------------------------------------------------------------
# PortRead wrapper
# ---------------------------------------------------------------------------

class _Server:
    """One PortRead --serve process per run: each regulation is decrypted once."""
    proc = None
    tmp = None
    n = 0

    @classmethod
    def call(cls, request: dict) -> dict:
        exe = proj(CONFIG["portRead"])
        if not exe.exists():
            sys.exit(f"PortRead missing: {exe}\nBuild: dotnet build {TOOL / 'PortRead'} -c Release")
        if cls.proc is None:
            cls.tmp = tempfile.TemporaryDirectory(prefix="portkit-")
            cls.proc = subprocess.Popen([str(exe), "--serve"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        text=True, encoding="utf-8", bufsize=1)
        cls.n += 1
        out = Path(cls.tmp.name) / f"r{cls.n}.json"
        cls.proc.stdin.write(json.dumps({"request": request, "out": str(out)}) + "\n")
        cls.proc.stdin.flush()
        line = cls.proc.stdout.readline().strip()
        if not line.startswith("OK "):
            sys.exit(f"PortRead failed: {line or 'process exited'}")
        data = json.loads(out.read_text(encoding="utf-8"))
        out.unlink()
        return data


def port_read(request: dict) -> dict:
    return _Server.call(request)


def cost_ratio(src, base, param: str, field: str, rid: int, cache: dict):
    """Median source/NR ratio of a cost field on rows both regulations share: the same ID-million block as rid
    (ammo shots 105xxxxxx) if it has 10+ shared rows, else the whole table; (None, n) below 10."""
    if (param, field) not in cache:
        sv = {r["id"]: r["cells"].get(field) for r in src.column(param, [field])}
        bv = {r["id"]: r["cells"].get(field) for r in base.column(param, [field])}
        num = lambda v: isinstance(v, (int, float)) and v > 0
        cache[(param, field)] = [(k, sv[k] / bv[k]) for k in sv.keys() & bv.keys() if num(sv[k]) and num(bv[k])]
    shared = cache[(param, field)]
    for pool in ([x for k, x in shared if k // 1000000 == rid // 1000000], [x for _, x in shared]):
        if len(pool) >= 10:
            return statistics.median(pool), len(pool)
    return None, len(shared)


class Regulation:
    """Lazy, cached row access to one regulation through PortRead batches."""

    def __init__(self, game: str, path: str):
        self.game = game
        self.path = str(path)
        self.defs = str(proj(CONFIG["games"][game]["defs"]))
        self.rows: dict[tuple[str, int], list[dict]] = {}
        self.missing: set[tuple[str, int]] = set()
        self.param_types: dict[str, str] = {}
        self.param_names: set[str] | None = None
        self.sha256: str | None = None

    def fetch(self, wanted: dict[str, set[int]]) -> None:
        requests = []
        for param, ids in wanted.items():
            todo = sorted(i for i in ids if (param, i) not in self.rows and (param, i) not in self.missing)
            if todo and (self.param_names is None or param in self.param_names):
                requests.append({"param": param, "ids": todo})
        if not requests:
            return
        data = port_read({"game": self.game, "regulation": self.path, "defs": self.defs, "params": requests})
        self.sha256 = data.get("regulationSha256")
        self.param_names = set(data.get("paramNames", []))
        for param, block in data["params"].items():
            if "error" in block:
                for i in wanted.get(param, ()):
                    self.missing.add((param, i))
                continue
            self.param_types[param] = block["paramType"]
            for row in block["rows"]:
                self.rows.setdefault((param, row["id"]), []).append(row)
            for i in block["missing"]:
                self.missing.add((param, i))

    def get(self, param: str, rid: int) -> dict | None:
        hit = self.rows.get((param, rid))
        return hit[0] if hit else None

    def column(self, param: str, fields: list[str]) -> list[dict]:
        data = port_read({"game": self.game, "regulation": self.path, "defs": self.defs,
                          "params": [{"param": param, "ids": "*", "fields": fields}]})
        block = data["params"].get(param, {})
        if "paramType" in block:
            self.param_types[param] = block["paramType"]
        return block.get("rows", [])

    def field_values(self, param: str, field: str) -> set:
        """All values one field takes across the whole param (cached)."""
        cache = self.__dict__.setdefault("_field_values", {})
        if (param, field) not in cache:
            try:
                cache[(param, field)] = {r.get("cells", r).get(field) for r in self.column(param, [field])}
            except Exception:
                cache[(param, field)] = set()
        return cache[(param, field)]

    def param_type(self, param: str) -> str | None:
        if param not in self.param_types:
            data = port_read({"game": self.game, "regulation": self.path, "defs": self.defs,
                              "params": [{"param": param, "ids": []}]})
            block = data["params"].get(param, {})
            self.param_types[param] = block.get("paramType")
            self.param_names = set(data.get("paramNames", []))
        return self.param_types[param]


# ---------------------------------------------------------------------------
# Reference schema from Paramdex Meta
# ---------------------------------------------------------------------------

REF_COND = re.compile(r"^\s*([A-Za-z0-9_]+)\s*(?:\(\s*([A-Za-z0-9_]+)\s*=\s*(-?\d+)\s*\))?\s*$")


def split_refs(text: str) -> list[str]:
    parts, depth, cur = [], 0, ""
    for ch in text:
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
        if ch == "," and depth == 0:
            parts.append(cur)
            cur = ""
        else:
            cur += ch
    if cur.strip():
        parts.append(cur)
    return parts


def parse_field_refs(attrib: dict) -> list[dict]:
    out = []
    if "Refs" in attrib:
        for part in split_refs(attrib["Refs"]):
            m = REF_COND.match(part)
            if not m:
                continue
            ref = {"kind": "param", "target": m.group(1)}
            if m.group(2):
                ref["when"] = {m.group(2): int(m.group(3))}
            out.append(ref)
    ext = attrib.get("ExtRefs", "")
    if "sfx" in ext.lower() or "ParticleAlias" in attrib:
        out.append({"kind": "fxr"})
    if ".bnk" in ext.lower() or "SoundAlias" in attrib:
        out.append({"kind": "sound"})
    if "MENU_Knowledge" in ext or "IconConfig" in attrib:
        out.append({"kind": "icon", "config": attrib.get("IconConfig", "Knowledge")})
    if "FmgRef" in attrib:
        out.append({"kind": "fmg", "fmg": attrib["FmgRef"]})
    if "FlagAlias" in attrib:
        out.append({"kind": "flag"})
    return out


def build_schema(game: str) -> dict:
    defs_dir = proj(CONFIG["games"][game]["defs"])
    meta_dir = proj(CONFIG["games"][game]["meta"])
    schema: dict[str, dict] = {}
    for meta_file in sorted(meta_dir.glob("*.xml")):
        def_file = defs_dir / meta_file.name
        if not def_file.exists():
            continue
        param_type = ET.parse(def_file).getroot().findtext("ParamType")
        root = ET.parse(meta_file).getroot()
        fields = root.find("Field")
        if fields is None or not param_type:
            continue
        refs = {}
        for e in fields:
            r = parse_field_refs(e.attrib)
            if r:
                refs[e.tag] = r
        types = {}
        for f in ET.parse(def_file).getroot().iter("Field"):
            m = re.match(r"\s*(\w+)\s+(\w+)", f.attrib.get("Def", ""))
            if m:
                types[m.group(2)] = m.group(1)
        schema[param_type] = {"layout": meta_file.stem, "fields": refs, "types": types}
    return schema


def schema_path(game: str) -> Path:
    return TOOL / "schema" / f"{game}-refs.json"


_SCHEMAS: dict[str, dict] = {}


def load_schema(game: str) -> dict:
    if game in _SCHEMAS:
        return _SCHEMAS[game]
    p = schema_path(game)
    if not p.exists() or '"types"' not in p.read_text(encoding="utf-8")[:200000]:
        write_json(p, {"game": game, "generatedFrom": CONFIG["games"][game], "paramTypes": build_schema(game)})
    _SCHEMAS[game] = load_json(p)["paramTypes"]
    return _SCHEMAS[game]


def cmd_schema(a) -> None:
    for game in (["er", "nr"] if a.game == "both" else [a.game]):
        s = build_schema(game)
        write_json(schema_path(game), {"game": game, "generatedFrom": CONFIG["games"][game], "paramTypes": s})
        n = sum(len(v["fields"]) for v in s.values())
        print(f"PASS|schema|game={game}|paramTypes={len(s)}|refFields={n}|out={schema_path(game)}")


# ---------------------------------------------------------------------------
# Reference extraction from a row
# ---------------------------------------------------------------------------

def is_id(v) -> bool:
    return isinstance(v, int) and not isinstance(v, bool) and v > 0 and v not in SENTINELS


def row_refs(param: str, row: dict, schema: dict, reg: Regulation):
    """Yield (field, kind, target_param_candidates|None, value, extra)."""
    ptype = reg.param_type(param)
    spec = schema.get(ptype or "", {}).get("fields", {})
    cells = row["cells"]
    for field, refs in spec.items():
        value = cells.get(field)
        if not is_id(value):
            continue
        params = []
        for ref in refs:
            if ref["kind"] == "param":
                cond = ref.get("when")
                if cond and any(cells.get(k) != v for k, v in cond.items()):
                    continue
                params.append(ref["target"])
            else:
                yield field, ref["kind"], None, value, ref
        if params:
            # Prefer the table matching the source suffix (BehaviorParam_PC -> AtkParam_Pc).
            suffix = param.split("_")[-1].lower() if "_" in param else ""
            params.sort(key=lambda t: 0 if suffix and t.lower().endswith("_" + suffix) else 1)
            yield field, "param", params, value, None
    for rel in RULES.get("extraRelations", []):
        if rel["from"] == param and is_id(cells.get(rel["field"])):
            yield rel["field"], "relation", [rel["to"]], cells[rel["field"]], rel
    for rel in RULES.get("additionalRefs", []):
        if rel["from"] == param and is_id(cells.get(rel["field"])):
            yield rel["field"], "param", [rel["to"]], cells[rel["field"]], None


def resolve_relation(reg: Regulation, rel: dict, value: int, cache: dict) -> list[int]:
    key = (rel["to"], rel["matchField"])
    if key not in cache:
        idx = defaultdict(list)
        for r in reg.column(rel["to"], [rel["matchField"]]):
            idx[r["cells"][rel["matchField"]]].append(r["id"])
        cache[key] = idx
    return cache[key].get(value, [])


# ---------------------------------------------------------------------------
# Row comparison
# ---------------------------------------------------------------------------

IGNORED_COMPARE = re.compile(r"^(pad|reserve|unk|unknown|disableParamReserve|endPadding)", re.I)


def abi_changed_fields(param_type: str | None, game_a: str, game_b: str) -> set[str]:
    """Fields whose physical type differs between the two games' layouts (values are not comparable)."""
    if not param_type or game_a == game_b:
        return set()
    ta = load_schema(game_a).get(param_type, {}).get("types", {})
    tb = load_schema(game_b).get(param_type, {}).get("types", {})
    return {k for k in ta if k in tb and ta[k] != tb[k]}


def compare_rows(a: dict, b: dict, skip: set[str] = frozenset()) -> list[str]:
    diffs = []
    for k, v in a["cells"].items():
        if IGNORED_COMPARE.match(k) or k not in b["cells"] or k in skip:
            continue
        w = b["cells"][k]
        if isinstance(v, float) or isinstance(w, float):
            try:
                if abs(float(v) - float(w)) > 1e-4:
                    diffs.append(k)
            except (TypeError, ValueError):
                if v != w:
                    diffs.append(k)
        elif v != w:
            diffs.append(k)
    return diffs


# ---------------------------------------------------------------------------
# closure
# ---------------------------------------------------------------------------

def parse_root(text: str) -> tuple[str, int]:
    param, _, rid = text.partition(":")
    return param, int(rid)


def walk(reg: Regulation, schema: dict, roots: list[tuple[str, int]], depth: int,
         leaf=None, no_expand: set[str] = frozenset(), all_occurrences=False):
    """Breadth-first PARAM closure, batched per level.

    leaf(level_nodes) -> set of (param, id) whose references are not followed (e.g. identical native rows).
    """
    nodes: dict[tuple[str, int], dict] = {}
    edges = []
    external = defaultdict(dict)  # kind -> value -> [owners]
    unresolved = []
    rel_cache: dict = {}
    frontier = {r: {"depth": 0, "from": "root"} for r in roots}
    level = 0
    while frontier and level <= depth:
        wanted = defaultdict(set)
        for (p, i) in frontier:
            wanted[p].add(i)
        reg.fetch(wanted)
        level_nodes = {}
        for (p, i), meta in frontier.items():
            row = reg.get(p, i)
            if row is None:
                continue
            node = {"param": p, "id": i, "depth": meta["depth"], "from": meta["from"],
                    "occurrences": len(reg.rows.get((p, i), []))}
            if row.get("name"):
                node["name"] = row["name"]
            nodes[(p, i)] = node
            level_nodes[(p, i)] = node
        stop = leaf(level_nodes) if leaf else set()
        pending = []  # (p, i, field, targets, value, owner)
        for (p, i), node in level_nodes.items():
            if p in no_expand or (p, i) in stop:
                continue
            occurrences = reg.rows.get((p, i), []) if all_occurrences else [reg.get(p, i)]
            for row in occurrences:
                for field, kind, targets, value, extra in row_refs(p, row, schema, reg):
                    owner = f"{p}:{i}.{field}"
                    if all_occurrences and row.get("occ", 0):
                        owner += f"[occ={row['occ']}]"
                    if kind == "relation":
                        for t in resolve_relation(reg, extra, value, rel_cache):
                            pending.append((p, i, field, [targets[0]], t, owner))
                    elif kind == "param":
                        pending.append((p, i, field, targets, value, owner))
                    else:
                        external[kind].setdefault(str(value), []).append(owner)
        alt_wanted = defaultdict(set)
        for _, _, _, targets, value, _ in pending:
            for t in targets:
                alt_wanted[t].add(value)
        reg.fetch(alt_wanted)
        nxt = {}
        for p, i, field, targets, value, owner in pending:
            hit = next((t for t in targets if reg.get(t, value) is not None), None)
            if hit is None:
                unresolved.append({"owner": owner, "value": value, "candidates": targets})
                continue
            edges.append({"from": f"{p}:{i}", "field": field, "to": f"{hit}:{value}"})
            key = (hit, value)
            if key not in nodes and key not in nxt:
                nxt[key] = {"depth": level + 1, "from": owner}
        frontier = nxt
        level += 1
    truncated = sorted(f"{p}:{i}" for (p, i) in frontier) if frontier else []
    return nodes, edges, external, unresolved, truncated


def cmd_closure(a) -> None:
    roots = [parse_root(r) for r in a.root]
    src = Regulation(a.game, a.regulation or default_source_regulation())
    schema = load_schema(a.game)
    tgt = None
    if not a.no_target:
        tgt = Regulation(a.target_game, a.target_regulation or default_target_regulation())

    def leaf(level_nodes):
        """Rows identical to the NR target are reused and not followed further (roots always expand)."""
        if tgt is None:
            return set()
        wanted = defaultdict(set)
        for (p, i), node in level_nodes.items():
            if node["depth"] > 0:
                wanted[p].add(i)
        tgt.fetch(wanted)
        same = set()
        for (p, i), node in level_nodes.items():
            if node["depth"] == 0:
                continue
            t = tgt.get(p, i)
            skip = abi_changed_fields(src.param_types.get(p), src.game, tgt.game)
            if t is not None and not compare_rows(src.get(p, i), t, skip):
                same.add((p, i))
        return same

    nodes, edges, external, unresolved, truncated = walk(src, schema, roots, a.depth, leaf, set(a.no_expand))

    # classify every row against the target
    summary = defaultdict(lambda: defaultdict(int))
    if tgt is not None:
        wanted = defaultdict(set)
        for (p, i) in nodes:
            wanted[p].add(i)
        tgt.fetch(wanted)
    for (p, i), node in nodes.items():
        if tgt is None:
            node["status"] = "UNCLASSIFIED"
        elif tgt.param_names is not None and p not in tgt.param_names:
            node["status"] = "TABLE_ABSENT_IN_TARGET"
        else:
            t = tgt.get(p, i)
            if t is None:
                node["status"] = "SOURCE_ONLY"
            else:
                d = compare_rows(src.get(p, i), t, abi_changed_fields(src.param_types.get(p), src.game, tgt.game))
                node["status"] = "NATIVE_SAME" if not d else "NATIVE_DIFFERENT"
                if d:
                    node["diffFields"] = d[:40]
                    node["diffCount"] = len(d)
        node["needsPrivateId"] = node["status"] in ("SOURCE_ONLY", "NATIVE_DIFFERENT")
        summary[p][node["status"]] += 1

    # FXRs the NR target already uses from the same row and field: the same effect, reused under its own ID
    # (a private copy loses offset-addressed siblings such as enchant sizes; spells5 ).
    native_fxr = {}
    if tgt is not None:
        refs = []
        for fxr, owners in external.get("fxr", {}).items():
            for owner in owners:
                param, rest = owner.split(":", 1)
                rid, field = rest.split(".", 1)
                refs.append((fxr, param, int(rid.split("[")[0]), field.split("[")[0], owner))
        want = defaultdict(set)
        for _, param, rid, _, _ in refs:
            want[param].add(rid)
        tgt.fetch(want)
        for fxr, param, rid, field, owner in refs:
            row = tgt.get(param, rid)
            if row and row["cells"].get(field) == int(fxr):
                native_fxr.setdefault(fxr, []).append(owner)

    rows_out = []
    for (p, i), node in sorted(nodes.items()):
        r = dict(node)
        if a.cells:
            r["cells"] = src.get(p, i)["cells"]
        rows_out.append(r)
    out = {
        "schema": "EldenNR.PortKit.Closure.v1",
        "source": {"game": a.game, "regulation": src.path, "sha256": src.sha256},
        "target": None if tgt is None else {"game": tgt.game, "regulation": tgt.path, "sha256": tgt.sha256},
        "roots": [f"{p}:{i}" for p, i in roots],
        "depthLimit": a.depth,
        "truncatedAtDepth": truncated,
        "summary": {p: dict(v) for p, v in sorted(summary.items())},
        "rows": rows_out,
        "edges": edges,
        "external": {k: v for k, v in sorted(external.items())},
        "externalNativeSameUse": {"fxr": native_fxr},
        "unresolvedRefs": unresolved,
        "note": "NATIVE_SAME rows are reused as-is and not expanded further. needsPrivateId rows require Reserve + full consumer remap.",
    }
    write_json(a.out, out)
    priv = sum(1 for n in nodes.values() if n["needsPrivateId"])
    print(f"PASS|closure|rows={len(nodes)}|needsPrivateId={priv}|external="
          + ",".join(f"{k}:{len(v)}" for k, v in sorted(external.items()))
          + f"|unresolved={len(unresolved)}|truncated={len(truncated)}|out={a.out}")


# ---------------------------------------------------------------------------
# idmap-init
# ---------------------------------------------------------------------------

def cmd_idmap_init(a) -> None:
    c = load_json(a.closure)
    params = defaultdict(dict)
    for r in c["rows"]:
        params[r["param"]][str(r["id"])] = r["id"] if r["status"] == "NATIVE_SAME" else None
    native = c.get("externalNativeSameUse", {})
    ext = {k: {v: (int(v) if v in native.get(k, {}) else None) for v in vals}
           for k, vals in c["external"].items() if k in ("fxr", "icon", "sound")}
    out = {
        "schema": "EldenNR.PortKit.IdMap.v1",
        "closure": str(Path(a.closure).resolve()),
        "howTo": "Fill null entries with Reserve-issued target IDs; keep a value equal to its key only when the "
                 "target asset/row is genuinely identical. Mapping to -1 means 'intentionally dropped' and needs a reason in 'dropped'.",
        "params": {p: dict(sorted(v.items(), key=lambda kv: int(kv[0]))) for p, v in sorted(params.items())},
        "external": ext,
        "dropped": {},
    }
    if Path(a.out).exists() and not a.force:
        sys.exit(f"refusing to overwrite {a.out} (use --force)")
    write_json(a.out, out)
    todo = sum(1 for v in params.values() for x in v.values() if x is None)
    print(f"PASS|idmap-init|privateIdsToReserve={todo}|out={a.out}")


# ---------------------------------------------------------------------------
# check
# ---------------------------------------------------------------------------

class Report:
    def __init__(self):
        self.items = []

    def add(self, level, check, obj, message, **detail):
        self.items.append({"level": level, "check": check, "object": obj, "message": message, **detail})

    def count(self, level):
        return sum(1 for i in self.items if i["level"] == level)


def load_idmap(path):
    if not path:
        return {}, {}, {}
    return load_idmap_data(load_json(path))


def load_idmap_data(m):
    fwd = {}
    for p, mp in m.get("params", {}).items():
        for k, v in mp.items():
            if v is not None:
                fwd[(p, int(k))] = int(v)
    ext = {}
    for kind, mp in m.get("external", {}).items():
        for k, v in mp.items():
            if v is not None:
                ext[(kind, int(k))] = int(v)
    return fwd, ext, m.get("dropped", {})


def text_lookup(msg_dir: Path, table: str, ids: list[int]) -> dict:
    spec = RULES["text"].get(table)
    if not spec or not ids:
        return {}
    requests = []
    for bnd, fmgs in spec.items():
        for fmg in fmgs:
            for suffix in ("", "_dlc01"):
                requests.append({"bnd": str(msg_dir / bnd), "fmg": fmg + suffix, "ids": ids})
    data = port_read({"fmg": requests})
    found = defaultdict(dict)
    for block in data["fmg"]:
        base = re.sub(r"_dlc01$", "", block["fmg"])
        for k, v in block.get("entries", {}).items():
            # DLC members override the base member in the effective game text.
            found[int(k)][base] = v
    return found


def parameter_text_lookup(reg: Regulation, msg_dir: Path, table: str, ids: list[int]) -> dict:
    """Check direct-ID HUD names separately from PARAM textId descriptions.

    NR 9545e873 HUD -> EA27E0 -> E5AB90 uses the actual instance arts ID,
    member 406 then 42. A textId name must not mask a missing direct-ID name.
    Info/Caption here remain textId coverage checks, not proof of every UI.
    """
    if table == "AttachEffectParam":
        # Affix name/info are resolved through attachTextId (tiers share one text row).
        reg.fetch({table: set(ids)})
        consumers = {}
        for rid in ids:
            row = reg.get(table, rid)
            tid = row["cells"].get("attachTextId", rid) if row else rid
            consumers[rid] = tid if tid is not None and tid >= 0 else rid
        found = text_lookup(msg_dir, table, sorted(set(consumers.values())))
        return {rid: dict(found.get(tid, {})) for rid, tid in consumers.items()}
    if table != "SwordArtsParam":
        return text_lookup(msg_dir, table, ids)
    reg.fetch({table: set(ids)})
    consumers = {}
    for rid in ids:
        row = reg.get(table, rid)
        consumers[rid] = row["cells"].get("textId", rid) if row else rid
    found = text_lookup(msg_dir, table, sorted(set(consumers.values()) | set(ids)))
    result = {}
    for rid, text_id in consumers.items():
        value = dict(found.get(text_id, {}))
        value.pop("ArtsName", None)
        if "ArtsName" in found.get(rid, {}):
            value["ArtsName"] = found[rid]["ArtsName"]
        result[rid] = value
    return result


def behavior_roots(cand, base, objects) -> list[tuple[str, int]]:
    weapons = [i for p, i in objects if p == "EquipParamWeapon"]
    if not weapons:
        return []
    cand.fetch({"EquipParamWeapon": set(weapons)})
    base.fetch({"EquipParamWeapon": set(weapons)})
    variations = {cand.get("EquipParamWeapon", w)["cells"].get("behaviorVariationId") for w in weapons
                  if cand.get("EquipParamWeapon", w) and base.get("EquipParamWeapon", w) is None}
    variations.discard(None)
    if not variations:
        return []
    rows = [r["id"] for r in cand.column("BehaviorParam_PC", ["variationId"]) if r["cells"]["variationId"] in variations]
    base.fetch({"BehaviorParam_PC": set(rows)})
    have = set(objects)
    return [("BehaviorParam_PC", i) for i in rows if base.get("BehaviorParam_PC", i) is None and ("BehaviorParam_PC", i) not in have]


def cmd_check(a) -> None:
    rep = Report()
    game = a.game
    schema = load_schema(game)
    cand = Regulation(game, a.candidate)
    base = Regulation(game, a.base or default_target_regulation())
    objects = [parse_root(o) for o in a.object]
    fwd, ext_map, dropped = load_idmap(a.idmap)
    closure = load_json(a.closure) if a.closure else None
    src = None
    if closure:
        src = Regulation(closure["source"]["game"], closure["source"]["regulation"])
    rev = {(p, t): s for (p, s), t in fwd.items()}

    from mapped_row_checks import check as check_mapped_rows
    check_mapped_rows(cand, rep, fwd)

    # 1. Walk the candidate closure from the objects; every new/changed row is in scope.
    #    behaviorVariationId is not a reference, so a new weapon's own BehaviorParam_PC rows (the attacks and bullets its
    # TAE judges reach) join the roots. Missing AtkParam rows leave bullets unable to deal damage.
    objects = objects + behavior_roots(cand, base, objects)
    nodes, edges, external, unresolved, _ = walk(cand, schema, objects, a.depth)
    wanted = defaultdict(set)
    for (p, i) in nodes:
        wanted[p].add(i)
    base.fetch(wanted)
    changed = []
    for (p, i) in nodes:
        b = base.get(p, i)
        if b is None or compare_rows(cand.get(p, i), b):
            changed.append((p, i))
    changed_set = set(changed)
    rep.add("INFO", "scope", "-", f"候选闭包 {len(nodes)} 行，其中相对基底新增/修改 {len(changed)} 行")

    from bullet_timing_checks import check as check_bullet_timing
    check_bullet_timing(cand, rep, nodes)
    if game == "nr":
        from ranged_ammo_checks import check as check_ranged_ammo
        check_ranged_ammo(cand, base, rep)

    if getattr(a, "spell_emission_profile", None):
        from spell_emission_checks import check as check_spell_emission
        check_spell_emission(cand, rep, set(nodes), load_json(a.spell_emission_profile), Regulation)

    if getattr(a, "native_ailment_profile", None):
        from native_ailment_checks import check as check_native_ailments
        check_native_ailments(cand, rep, set(nodes), load_json(a.native_ailment_profile), Regulation)

    if getattr(a, "ground_impact_profile", None):
        from ground_impact_checks import check as check_ground_impact
        check_ground_impact(cand, rep, nodes, load_json(a.ground_impact_profile), Regulation)

    if getattr(a, "weapon_emission_profile", None):
        from weapon_emission_checks import check as check_weapon_emission
        check_weapon_emission(cand, rep, nodes, load_json(a.weapon_emission_profile))

    if getattr(a, "staged_homing_profile", None):
        from staged_homing_checks import check as check_staged_homing
        check_staged_homing(cand, rep, nodes, load_json(a.staged_homing_profile))

    if getattr(a, "weapon_route_profile", None):
        from weapon_route_checks import check as check_weapon_routes
        check_weapon_routes(cand, rep, nodes, load_json(a.weapon_route_profile))

    if getattr(a, "charged_affix_behavior_profile", None):
        from charged_affix_behavior_checks import check as check_charged_affix_behaviors
        check_charged_affix_behaviors(cand, rep, load_json(a.charged_affix_behavior_profile))

    if game == "nr":
        from skill_cooldown_checks import check as check_skill_cooldown
        check_skill_cooldown(cand, base, rep, nodes)
        from self_target_checks import check as check_self_target
        check_self_target(cand, rep, set(nodes) | set(objects))
        if "state-type-collision" not in a.skip:
            from state_type_collision import check as check_state_type_collision
            check_state_type_collision(cand, src, rev, rep, changed)
        if "nr-default-zero" not in a.skip:
            from nr_default_zero import check as check_nr_default_zero
            check_nr_default_zero(cand, base, rep, changed)

    # 2. Dangling references inside changed rows. A dangling value that is a SOURCE_ONLY row of the
    #    source closure means that row was never migrated: FAIL.
    closure_status = {}
    if closure:
        closure_status = {(r["param"], r["id"]): r["status"] for r in closure["rows"]}
    for u in unresolved:
        p, _, rest = u["owner"].partition(":")
        rid = int(rest.split(".")[0])
        if (p, rid) not in changed_set:
            continue
        lost = [t for t in u["candidates"] if closure_status.get((t, u["value"])) == "SOURCE_ONLY"]
        if lost:
            rep.add("FAIL", "missing-row", u["owner"],
                    f"引用 {lost[0]}:{u['value']}，这是源闭包里 NR 没有的行，但没有迁入候选（漏迁或应重映射）", value=u["value"])
        else:
            # A row the base does not have cannot inherit a native leftover: its dangling reference is the port's.
            # Exception: the base itself uses the same value in the same field (a native convention value,
            # e.g. NR deep weapon affixes share overrideEffectId 2100 across tiers) -> WARN.
            level = "FAIL" if base.get(p, rid) is None else "WARN"
            field = rest.split(".", 1)[1] if "." in rest else None
            if level == "FAIL" and field and u["value"] in base.field_values(p, field):
                level = "WARN"
                rep.add(level, "dangling-ref", u["owner"],
                        f"引用 {u['value']} 在 {u['candidates']} 中都不存在（基底同字段已有此值，按原生约定值处理）", value=u["value"])
                continue
            rep.add(level, "dangling-ref", u["owner"], f"引用 {u['value']} 在 {u['candidates']} 中都不存在", value=u["value"])

    native_fields = set()
    if src is not None and a.idmap:
        from native_field_authority import verify_native_fields
        native_fields = verify_native_fields(sys.modules[__name__], cand, base, src, load_json(a.idmap), rep)

    # 3. Source ID leaks: a changed row still points at a source ID that the idmap remapped elsewhere.
    src_param_ids = {}
    if closure:
        for r in closure["rows"]:
            src_param_ids.setdefault(r["id"], set()).add(r["param"])
    for e in edges:
        p, _, rid = e["from"].partition(":")
        if (p, int(rid)) not in changed_set:
            continue
        tp, _, tid = e["to"].partition(":")
        tid = int(tid)
        mapped = fwd.get((tp, tid))
        if mapped is not None and mapped != tid and (p, int(rid), e["field"]) not in native_fields:
            rep.add("FAIL", "source-id-leak", f"{e['from']}.{e['field']}",
                    f"仍指向源 {tp}:{tid}，ID 表要求改为 {mapped}", value=tid, expected=mapped)
    for kind, values in external.items():
        for v, owners in values.items():
            v = int(v)
            mapped = ext_map.get((kind, v))
            for owner in owners:
                p, _, rest = owner.partition(":")
                if (p, int(rest.split(".")[0])) not in changed_set:
                    continue
                if mapped is not None and mapped != v:
                    rep.add("FAIL", "source-id-leak", owner, f"{kind} 仍为源编号 {v}，ID 表要求 {mapped}", value=v, expected=mapped)
    # References from changed rows to rows that exist in NR with different content than the source:
    # one warning per target row (the porter must have decided "reuse NR native" or "private copy").
    if closure:
        collisions = defaultdict(list)
        for e in edges:
            p, _, rid = e["from"].partition(":")
            if (p, int(rid)) not in changed_set:
                continue
            tp, _, tid = e["to"].partition(":")
            key = (tp, int(tid))
            if closure_status.get(key) == "NATIVE_DIFFERENT" and key not in fwd and key not in changed_set:
                collisions[key].append(f"{e['from']}.{e['field']}")
        for (tp, tid), owners in sorted(collisions.items()):
            rep.add("WARN", "native-collision", f"{tp}:{tid}",
                    f"{len(owners)} 处引用（如 {owners[0]}）指向源与 NR 同号但内容不同的行；在 ID 表写 {tid}→{tid} 表示有意复用 NR 原生",
                    referrers=owners)

    # 4. Costs (FP/MP/stamina). Rule 3A: source value / the source:NR ratio measured on the rows both
    # regulations share (ERR arts FP 24.5x NR, ERR ammo-shot stamina exactly 15x, ER vanilla 1x); /10 when too few
    # shared rows. The old blanket /10 stays accepted for earlier ports.
    cost_overrides = load_json(a.cost_overrides) if a.cost_overrides else {}
    ratios: dict = {}
    # Source policy: actions from ERR, FP/stamina from vanilla ER. With --numeric-source the vanilla row of the
    # same source ID is the exact expected value; rows vanilla ER lacks (ERR-only content) keep the ratio rule.
    vanilla = Regulation("er", a.numeric_source) if a.numeric_source else None
    if src is not None and "cost" not in a.skip:
        pairs = [(p, i, rev[(p, i)]) for (p, i) in changed if (p, i) in rev]
        sw = defaultdict(set)
        for p, _, s in pairs:
            sw[p].add(s)
        src.fetch(sw)
        if vanilla is not None:
            vanilla.fetch(sw)
        for p, i, s in pairs:
            fields = RULES["costFields"].get(p)
            if not fields:
                continue
            crow, srow = cand.get(p, i)["cells"], src.get(p, s)
            if srow is None:
                continue
            srow = srow["cells"]
            for f in fields:
                if f not in crow or f not in srow:
                    continue
                sv, cv = srow[f], crow[f]
                if not isinstance(sv, (int, float)) or sv <= 0:
                    continue
                ov = cost_overrides.get(f"{p}:{i}", {}).get(f)
                if ov is not None:
                    level = "PASS" if cv == ov else "FAIL"
                    rep.add(level, "cost", f"{p}:{i}.{f}", f"用户指定 {ov}，实际 {cv}（源 {sv}）")
                    continue
                vrow = vanilla.get(p, s) if vanilla is not None else None
                if vrow is not None and isinstance(vrow["cells"].get(f), (int, float)):
                    vv = vrow["cells"][f]
                    if cv != vv:
                        rep.add("FAIL", "cost", f"{p}:{i}.{f}", f"应取 ER 原版 {vv}，实际 {cv}（ERR 源 {sv}）")
                    continue
                r, n = cost_ratio(src, base, p, f, i, ratios)
                want = round(sv / r) if r else int(round(sv / 10))
                expected = {int(sv // 10), int(round(sv / 10))} | ({int(sv // r), want} if r else set())
                if cv in expected:
                    continue
                how = f"按共有 {n} 行实测比值 {r:.3g}" if r else "共有行不足，按 ÷10"
                if cv == sv and sv >= 10 and (r is None or r >= 2):
                    rep.add("FAIL", "cost", f"{p}:{i}.{f}", f"未换算：源 {sv}，实际 {cv}，{how}应为 {want}", ratio=r)
                else:
                    rep.add("WARN", "cost", f"{p}:{i}.{f}", f"源 {sv}，{how}应为 {want}，实际 {cv}；若是设计改动请写入 --cost-overrides",
                            ratio=r)

    # 5. Acquisition / training ground / icon / text for each object.
    for p, i in objects:
        row = cand.get(p, i)
        if row is None:
            rep.add("FAIL", "object", f"{p}:{i}", "候选 regulation 中不存在该对象")
            continue
        c = row["cells"]
        for rule in ([] if "acquisition" in a.skip else RULES["acquisition"].get(p, [])):
            v = c.get(rule["field"])
            ok = (v == rule["equals"]) if "equals" in rule else (v not in rule.get("notIn", []))
            if not ok:
                rep.add("FAIL", "acquisition", f"{p}:{i}.{rule['field']}", f"{rule['message']}（实际 {v}）")
        if "icon" not in a.skip and "iconField" in RULES["objects"].get(p, {}):
            f = RULES["objects"][p]["iconField"]
            icon = c.get(f)
            if not is_id(icon):
                rep.add("FAIL", "icon", f"{p}:{i}.{f}", f"图标为空（{icon}）")
            elif src is not None and (p, i) in rev:
                srow = src.get(p, rev[(p, i)])
                if srow and srow["cells"].get(f) == icon and (("icon", icon) in ext_map and ext_map[("icon", icon)] != icon):
                    rep.add("FAIL", "icon", f"{p}:{i}.{f}", f"仍为源图标编号 {icon}")
    if game == 'nr':
        if 'icon' not in a.skip:
            from knowledge_icons import check as check_knowledge_icons
            check_knowledge_icons(sys.modules[__name__], cand, base, rep, objects,
                                  Path(a.out).parent / (Path(a.out).stem + '-knowledge-cache'))
        from effect_bank import check as check_effect_bank
        check_effect_bank(sys.modules[__name__], cand, base, rep, changed,
                          Path(a.out).parent / (Path(a.out).stem + '-effect-cache'), skip=set(a.skip),
                          fxr_map={v: t for (k, v), t in ext_map.items() if k == 'fxr' and t is not None} if a.idmap else None,
                          src=src, rev=rev)
        if closure and a.idmap and 'native-reuse' not in a.skip:
            from native_reuse import check as check_native_reuse
            check_native_reuse(sys.modules[__name__], cand, base, src, rep, closure, fwd, ext_map,
                               Path(a.out).parent / (Path(a.out).stem + '-native-cache'), vanilla=vanilla)

    if game == "nr" and "discovery" not in a.skip:
        import discovery_coverage
        discovery_coverage.check(rep, cand, base)

    # Pools (e.g. MagicTable / CustomWeapon -> ItemTable) must reference new objects for normal acquisition.
    if "acquisition-pool" not in a.skip:
        for p in sorted({p for p, _ in objects}):
            for pool in RULES["objects"].get(p, {}).get("pools", []):
                rows = cand.column(pool["param"], pool["fields"])
                holders = defaultdict(list)
                for r in rows:
                    for f in pool["fields"]:
                        if f in r["cells"]:
                            holders[r["cells"][f]].append(r["id"])
                then = pool.get("then")
                then_refd = None
                if then:
                    trows = cand.column(then["param"], then["fields"])
                    then_refd = {r["cells"][f] for r in trows for f in then["fields"] if f in r["cells"]}
                for op, oi in objects:
                    if op != p:
                        continue
                    if oi not in holders:
                        rep.add(pool.get("level", "WARN"), "acquisition", f"{p}:{oi}",
                                f"没有任何 {pool['param']} 行引用它：{pool['message']}")
                    elif then and not any(h in then_refd for h in holders[oi]):
                        rep.add(pool.get("level", "WARN"), "acquisition", f"{p}:{oi}",
                                f"{pool['param']} {sorted(set(holders[oi]))[:5]}：{then['message']}")

    # 6. Text.
    msg_dir = Path(a.msg_dir) if a.msg_dir else Path(a.candidate).parent / "msg" / "zhocn"
    if "text" in a.skip:
        pass
    elif msg_dir.exists():
        for p in sorted({p for p, _ in objects}):
            ids = [i for op, i in objects if op == p]
            found = parameter_text_lookup(cand, msg_dir, p, ids)
            need = RULES["textRequired"].get(p, [])
            for i in ids:
                for fmg in need:
                    if not found.get(i, {}).get(fmg):
                        rep.add("FAIL", "text", f"{p}:{i}", f"{msg_dir.name} 缺少 {fmg} 文本")
                if p == "SwordArtsParam" and not found.get(i, {}).get("ArtsInfo"):
                    rep.add("WARN", "text", f"{p}:{i}",
                            f"{msg_dir.name} 缺少 ArtsInfo 简要说明；ArtsCaption 存在不能证明武器说明入口完整")
            # English players read msg/engus; every Chinese row needs an English row without CJK.
            en_dir = msg_dir.parent / "engus"
            if msg_dir.name == "zhocn" and en_dir.exists() and "text-en" not in a.skip:
                found_en = parameter_text_lookup(cand, en_dir, p, ids)
                for i in ids:
                    for fmg, zh in found.get(i, {}).items():
                        en = found_en.get(i, {}).get(fmg)
                        if zh and (not en or re.search(r"[぀-ヿ一-鿿]", en)):
                            rep.add("FAIL", "text-en", f"{p}:{i}", f"engus {fmg} 缺少英文（中文：{zh[:20]}）")
            # Traditional Chinese players read msg/zhotw; every Chinese row needs a Traditional Chinese row
            # without English-only fallback or obvious Simplified-only character leaks.
            tw_dir = msg_dir.parent / "zhotw"
            if msg_dir.name == "zhocn" and tw_dir.exists() and "text-tw" not in a.skip:
                _tw_sc_leaks = set(
                    "圣愿涂恒蝎杰范丑尸并冲御脏尽划汇赞尝摆术几胜获别筑辟纤签坛启"
                    "体双铁剑枪战护赐遗渊难选设关闭确奖励击杀伤统计语装观圆厅链坠简团员号码"
                    "气无时显晓暂权条来极构样档检树栏欢残毁决没冻减凤凭凯凿则刚创删剂剥剧动劲劳势"
                    "区医华协单卖卢卫却厂厉压厌参变叙叶叹听鸣咏哑"
                    "马鱼鸟鸦鹰麦黄齐齿龄龟盘轮辅轻载较辉辑输转轰软轴斩断"
                )
                found_tw = parameter_text_lookup(cand, tw_dir, p, ids)
                for i in ids:
                    for fmg, zh in found.get(i, {}).items():
                        tw = found_tw.get(i, {}).get(fmg)
                        if not zh:
                            continue
                        if not tw:
                            rep.add("FAIL", "text-tw", f"{p}:{i}", f"zhotw {fmg} 缺少繁体（简体：{zh[:20]}）")
                        elif re.search(r"[\u3400-\u9fff]", zh) and not re.search(r"[\u3400-\u9fff\uf900-\ufaff]", tw):
                            rep.add("FAIL", "text-tw", f"{p}:{i}", f"zhotw {fmg} 疑似英文回退（{tw[:24]}）")
                        else:
                            leaked = [c for c in tw if c in _tw_sc_leaks]
                            if leaked:
                                rep.add("FAIL", "text-tw", f"{p}:{i}",
                                        f"zhotw {fmg} 含简体漏字 {''.join(dict.fromkeys(leaked))[:8]}（{tw[:20]}）")
            # Japanese players read msg/jpnjp; every Chinese row needs a Japanese row without English fallback
            # or Simplified-Chinese-only character leaks (verified zero-FP against official NR+ER Japanese).
            jp_dir = msg_dir.parent / "jpnjp"
            if msg_dir.name == "zhocn" and jp_dir.exists() and "text-ja" not in a.skip:
                _ja_sc_leaks = set(
                    "丑专业东个为义习书产亲从们众优伟传伤兰关冲决冻减几凤凭凯击凿划则刚创删剂剑剧动劲劳势华协单卖卫厂厅压厌发变叹听启员咏哑团圆圣坛坠头奖对导尝尸师并开录愿战护摆斩无时显晓暂术杀杰极构枪栏树样档检欢毁气汇涂渊灵电盘码确筑签类纤统胜脏艺节苍苏范荡荣药莲获营萨蓝蝎见观计设语贝赐赞车转轮软轰轴轻载较辅辉辑输辟过运还这进远连选遗针钟钢钱铁铃铜铭银铸链销锁锅锋锐错锤键锻镇镜长门闭难页顺须领频题颜额颠风飞马鱼鸟鸣鸦鹰齐齿龄龙龟"
                )
                found_ja = parameter_text_lookup(cand, jp_dir, p, ids)
                for i in ids:
                    for fmg, zh in found.get(i, {}).items():
                        ja = found_ja.get(i, {}).get(fmg)
                        if not zh:
                            continue
                        if not ja:
                            rep.add("FAIL", "text-ja", f"{p}:{i}", f"jpnjp {fmg} 缺少日语（中文：{zh[:20]}）")
                        elif re.search(r"[\u3400-\u9fff]", zh) and not re.search(r"[\u3040-\u30ff\u3400-\u9fff\uf900-\ufaff]", ja):
                            rep.add("FAIL", "text-ja", f"{p}:{i}", f"jpnjp {fmg} 疑似英文回退（{ja[:24]}）")
                        else:
                            leaked = [c for c in ja if c in _ja_sc_leaks]
                            if leaked:
                                rep.add("FAIL", "text-ja", f"{p}:{i}",
                                        f"jpnjp {fmg} 含简体中文漏字 {''.join(dict.fromkeys(leaked))[:8]}（{ja[:20]}）")
        if "affinity-name" not in a.skip:
            import affinity_names
            affinity_names.check(sys.modules[__name__], rep, cand, base, objects, msg_dir)
    else:
        rep.add("WARN", "text", "-", f"未找到文本目录 {msg_dir}，跳过文本检查（用 --msg-dir 指定）")

    # Weapon synchronization additionally includes inverse carrier relations.
    # The regular forward walker cannot reach CustomWeapon from a weapon row.
    if any(p == "EquipParamWeapon" for p, _ in objects) and "intrinsic" not in a.skip:
        import sync
        sync.check_intrinsics(a, sys.modules[__name__], rep, cand, base, objects, msg_dir, fwd)

    # HUD slot references are checked even on unchanged explicit roots. Zero
    # is a real Magic branch selector, despite being a sentinel for other refs.
    if a.game == "nr" and "hud-spell" not in a.skip and any(p == "EquipParamWeapon" for p, _ in objects):
        import weapon_nr
        weapon_nr.check_hud_spells(sys.modules[__name__], rep, cand, objects)
    if a.game == "nr" and "art-carrier" not in a.skip and any(p == "EquipParamWeapon" for p, _ in objects):
        import weapon_nr
        weapon_nr.check_art_carriers(sys.modules[__name__], rep, cand, objects)
    if a.game == "nr" and "attack-subcategory" not in a.skip and any(p == "Magic" for p, _ in objects):
        import attack_subcategory
        attack_subcategory.check_spells(sys.modules[__name__], rep, cand, objects)

    if a.game == "nr" and "intrinsic-display" not in a.skip and any(p == "EquipParamWeapon" for p, _ in objects):
        import intrinsic_display
        intrinsic_display.check(sys.modules[__name__], rep, cand, objects,
            msg_dir if 'text' not in a.skip and msg_dir.exists() else None)

    # 6b. Weapon body NR adaptation: NR-uniform system fields, scaling scale, new category, art icon.
    new_types = set()
    if any(p == "EquipParamWeapon" for p, _ in objects) and "weapon-nr" not in a.skip:
        import weapon_nr
        donors = {l: r for l, _, r in (d.partition("=") for d in a.donor)}
        weapon_nr.check(a, sys.modules[__name__], rep, cand, base, src, rev, objects, donors, cost_overrides)
        if "port-completeness" not in a.skip:
            weapon_nr.check_port_completeness(sys.modules[__name__], rep, cand, base, objects, donors, cost_overrides)
        if "behavior-parity" not in a.skip:
            weapon_nr.check_behavior_parity(sys.modules[__name__], rep, cand, base, src, rev, objects, cost_overrides,
                                            Path(a.out).parent / "behavior-parity")
            weapon_nr.check_attack_state_owners(sys.modules[__name__], rep, cand, base, src, objects,
                                               Path(a.out).parent / "behavior-parity", getattr(a, 'attack_state_profile', None))
        if "attack-subcategory" not in a.skip:
            import attack_subcategory
            attack_subcategory.check(sys.modules[__name__], rep, cand, objects, Path(a.out).parent / "behavior-parity")
        if "anim-coverage" not in a.skip:
            from port_gates import check_animation_coverage
            check_animation_coverage(sys.modules[__name__], rep, cand, base, src, rev, objects, cost_overrides,
                                     Path(a.out).parent / "anim-coverage", route_profile=getattr(a, 'constant_route_profile', None))
        if "tae-category-identity" not in a.skip:
            from port_gates import check_tae_category_identity
            check_tae_category_identity(sys.modules[__name__], rep, cand, base, objects,
                                        Path(a.out).parent / "tae-category-identity")
        prof = weapon_nr.native_profile(sys.modules[__name__], list(cand.get(*objects[0])["cells"]))             if cand.get(*objects[0]) and objects[0][0] == "EquipParamWeapon" else None
        if prof:
            new_types = {f"EquipParamWeapon:{i}" for p, i in objects if p == "EquipParamWeapon" and cand.get(p, i)
                         and str(cand.get(p, i)["cells"].get("wepType")) not in prof["wepTypes"]}

    # 6b'. Hit-slot reinforce ladders and ailment row shape; independent of weapon-nr so slot-only
    #      repairs of shipped weapons can skip the body checks and keep these.
    if a.game == "nr" and any(p == "EquipParamWeapon" for p, _ in objects) \
            and not {"hit-ladder", "ailment-shape"} <= set(a.skip):
        import ailment_gates
        ailment_gates.check(sys.modules[__name__], rep, cand, base, objects, changed_set, a.skip)

    # 6c. New HKS identity branches must be reachable from the candidate PARAM.
    if a.game == "nr" and "hks-param-binding" not in a.skip:
        import hks_param_binding
        hks_param_binding.check(sys.modules[__name__], rep, cand, base, a)

    # 7. Donor diff (informational): what differs from the NR native reference object.
    donor_out = []
    for d in a.donor:
        left, _, right = d.partition("=")
        lp, li = parse_root(left)
        rp, ri = parse_root(right)
        base.fetch({rp: {ri}})
        cand.fetch({lp: {li}})
        x, y = cand.get(lp, li), base.get(rp, ri)
        if x is None or y is None:
            rep.add("WARN", "donor", d, "对象或 donor 行不存在")
            continue
        diffs = compare_rows(x, y)
        groups = defaultdict(list)
        for f in diffs:
            g = next((name for name, pat in RULES["donorGroups"].items() if re.search(pat, f, re.I)), "other")
            groups[g].append({"field": f, "object": x["cells"][f], "donor": y["cells"][f]})
        donor_out.append({"object": left, "donor": right, "groups": groups})
        for g in RULES["donorMustMatch"]:
            for item in groups.get(g, []):
                if left in new_types and item["field"] == "sortGroupId":
                    continue  # new category: independent sort group is required (weapon_nr category gate)
                rep.add("WARN", "donor", f"{left}.{item['field']}",
                        f"与原生 donor {right} 不同（{item['object']} vs {item['donor']}），{g} 类字段通常应跟随 NR 原生")

    if getattr(a, "attack_links", None):
        from attack_links import check_attack_links
        check_attack_links(cand, rep, a.attack_links)

    fails, warns = rep.count("FAIL"), rep.count("WARN")
    out = {
        "schema": "EldenNR.PortKit.Check.v1",
        "candidate": {"regulation": cand.path, "sha256": cand.sha256},
        "base": {"regulation": base.path, "sha256": base.sha256},
        "objects": [f"{p}:{i}" for p, i in objects],
        "result": "FAIL" if fails else "PASS",
        "counts": {"FAIL": fails, "WARN": warns},
        "items": rep.items,
        "donorDiff": donor_out,
        "changedRows": [f"{p}:{i}" for p, i in sorted(changed)],
        "boundary": "Mechanical checks only. Visibility, animation, hit timing and feel still need the user's in-game test.",
    }
    write_json(a.out, out)
    md = Path(a.out).with_suffix(".md")
    lines = [f"# PortKit 检查：{out['result']}（FAIL {fails} / WARN {warns}）", "",
             f"候选：`{cand.path}`", f"对象：{', '.join(out['objects'])}", "",
             "| 级别 | 检查 | 位置 | 说明 |", "|---|---|---|---|"]
    order = {"FAIL": 0, "WARN": 1, "INFO": 2, "PASS": 3}
    for it in sorted(rep.items, key=lambda x: order.get(x["level"], 9)):
        lines.append(f"| {it['level']} | {it['check']} | `{it['object']}` | {it['message']} |")
    md.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{out['result']}|check|FAIL={fails}|WARN={warns}|changedRows={len(changed)}|out={a.out}")
    sys.exit(1 if fails else 0)


# ---------------------------------------------------------------------------
# design-sheet
# ---------------------------------------------------------------------------

def cmd_design_sheet(a) -> None:
    c = load_json(a.closure)
    src = Regulation(c["source"]["game"], c["source"]["regulation"])
    rows = {(r["param"], r["id"]): r for r in c["rows"]}
    wanted = defaultdict(set)
    for (p, i) in rows:
        wanted[p].add(i)
    src.fetch(wanted)
    children = defaultdict(list)
    for e in c["edges"]:
        children[e["from"]].append(e["to"])

    def subtree(root):
        seen, stack = set(), [root]
        while stack:
            k = stack.pop()
            if k in seen:
                continue
            seen.add(k)
            stack.extend(children.get(k, []))
        return seen

    # Names from source text (ERR keeps spell/weapon names in item msgbnd).
    names = {}
    msg = Path(c["source"]["regulation"]).parent / "msg" / "zhocn"
    for key in c["roots"]:
        p, i = parse_root(key)
        for bnd, fmgs in RULES["sourceNames"].get(p, {}).items():
            data = port_read({"fmg": [{"bnd": str(msg / bnd), "fmg": f, "ids": [i]} for f in fmgs]})
            for b in data["fmg"]:
                if str(i) in b.get("entries", {}):
                    names.setdefault(key, b["entries"][str(i)])

    lines = ["# 移植设计单（开工前确认一次）", "",
             "每项给出默认方案；用户只需在“确认/修改”列写不同意见。确认后的值写进 cost-overrides / 制作记录，测试中不再改设计。", ""]
    roots = set(c["roots"])
    weapons = {i: src.get(p, i)["cells"] for p, i in map(parse_root, c["roots"])
               if p == "EquipParamWeapon" and src.get(p, i)}
    arts = {w["swordArtsParamId"] for w in weapons.values() if is_id(w.get("swordArtsParamId"))}
    src.fetch({"SwordArtsParam": arts})
    model_rows = {}
    if weapons:
        import model_gates
        model_rows = model_gates.design_rows(sys.modules[__name__], src, weapons, Path(a.out).parent / "design-sheet-models")
    for key in c["roots"]:
        p, i = parse_root(key)
        if p == "EquipParamGoods" and f"Magic:{i}" in roots:
            continue  # spell item companion row: covered by the Magic section
        r = src.get(p, i)
        if r is None:
            continue
        cells = r["cells"]
        sub = subtree(key)
        lines += [f"## {names.get(key, key)}（{key}）", "", "| 项目 | 源内容 | 默认方案 | 确认/修改 |", "|---|---|---|---|"]
        root_status = rows.get((p, i), {}).get("status")
        if root_status == "NATIVE_DIFFERENT":
            lines.append(f"| NR 已有同 ID 对象 | 与 NR 有 {rows[(p, i)].get('diffCount')} 个字段不同 | 只同步用户点名的动作/战技/机制，其余保持 NR | |")
        for f in RULES["costFields"].get(p, []):
            v = cells.get(f)
            if isinstance(v, (int, float)) and v > 0:
                lines.append(f"| 消耗 {f} | {v} | {int(v // 10)}（÷10） | |")
        bullets = [k for k in sub if k.startswith("Bullet:")]
        multi = []
        for k in bullets:
            bp, bi = parse_root(k)
            br = src.get(bp, bi)
            if br and br["cells"].get("numShoot", 1) > 1:
                multi.append(f"{bi}×{br['cells']['numShoot']}")
        if bullets:
            lines.append(f"| 弹体数量 | {len(bullets)} 个 Bullet；多发：{', '.join(multi) or '无'} | 保持源数量 | |")
        limits = {}
        for k in bullets:
            br = src.get(*parse_root(k))
            g = br["cells"].get("createLimitGroupId", 0) if br else 0
            if is_id(g):
                limits.setdefault(g, []).append(k.split(":")[1])
        if limits:
            src.fetch({"BulletCreateLimitParam": set(limits)})
            desc = []
            for g, bs in sorted(limits.items()):
                lr = src.get("BulletCreateLimitParam", g)
                n = lr["cells"].get("limitNum_byGroup") if lr else "?"
                each = "每名施法者" if lr and lr["cells"].get("isLimitEachOwner") else "全场"
                desc.append(f"组{g}：{each}最多{n}个（{len(bs)} 个 Bullet）")
            lines.append(f"| 同时存在上限 | {'; '.join(desc)} | 保持源上限；NR 没有的限制组要一起迁入 | |")
        if p == "Magic":
            charge = cells.get("mp_charge", 0) > 0 or cells.get("stamina_charge", 0) > 0
            lines.append(f"| 蓄力 | {'有（mp_charge/stamina_charge）' if charge else '源未声明蓄力消耗'} | 只保留源实际阶段，不新增 | |")
            lines.append("| 施法符文/触媒特效 | castSfxId/fireSfxId 见闭包 | 用 NR 同触媒原生法术的符文接收链 | |")
            lines.append("| 训练场/取得 | - | 训练场魔法列表 + 法杖/圣印记 MagicTable 抽选 | |")
        if p == "EquipParamWeapon":
            art = cells.get("swordArtsParamId")
            kind = ((src.get("SwordArtsParam", art) or {}).get("cells") or {}).get("swordArtsTypeNew") if is_id(art) else None
            if kind:
                lines.append(f"| 战技 | swordArtsParamId={art}（swordArtsTypeNew={kind}） | 固定源战技；NR 的 swordArtsType 填 {kind}"
                             f"（ER 的 swordArtsType 为 0，不照搬）；强化与稀有度按 NR 同档 donor | |")
            else:
                lines.append(f"| 战技 | swordArtsParamId={art} | 固定源战技；强化与稀有度按 NR 同档 donor | |")
            if i in model_rows:
                lines.append(model_rows[i])
            import ailment_gates
            hit_row = ailment_gates.design_row(sys.modules[__name__], src, cells)
            if hit_row:
                lines.append(hit_row)
            lines.append("| 平衡对标 | - | NR 同类别、同品质原生武器 | |")
            lines.append("| 取得 | - | 原生掉落 ItemTable，同属性变体合计一份权重 | |")
            import weapon_nr
            nat = weapon_nr.native_regulation(sys.modules[__name__])
            nat.fetch({p: {i}})
            lines += weapon_nr.design_rows(sys.modules[__name__], cells, (nat.get(p, i) or {}).get("cells"))
        ailments = []
        buffs = []
        perfect = []
        for k in sub:
            kp, ki = parse_root(k)
            rr = src.get(kp, ki)
            if not rr:
                continue
            for f in RULES["ailmentFields"]:
                if isinstance(rr["cells"].get(f), (int, float)) and rr["cells"][f] > 0:
                    ailments.append(f"{k}.{f}={rr['cells'][f]}")
            if kp == "SpEffectParam":
                if any(isinstance(rr["cells"].get(f), (int, float)) and abs(rr["cells"][f] - 1) > 1e-6 for f in RULES["buffRateFields"]):
                    buffs.append(k)
                if RULES["perfectTimingSpEffect"]["min"] <= ki <= RULES["perfectTimingSpEffect"]["max"]:
                    perfect.append(k)
        if ailments:
            lines.append(f"| 异常状态 | {'; '.join(ailments[:6])}{' …' if len(ailments) > 6 else ''} | 武器走 NR 原生异常量表 Owner；法术/战技用 NR 兼容异常 Owner，不新写词条 | |")
        if buffs:
            lines.append(f"| BUFF | {', '.join(buffs[:6])} | 按 NR BUFF 完整适配（施加/刷新/清除/图标/文本），查重复用 | |")
        if perfect:
            lines.append(f"| 完美时机加速 | {', '.join(perfect[:6])} | 移除整个闭包（项目 3A） | |")
        unique = []
        for e in c["edges"]:
            if e["from"] != key or not e["to"].startswith("SpEffectParam:"):
                continue
            if not re.match(RULES["mechanismRootFields"], e["field"]):
                continue
            st = rows.get(parse_root(e["to"]), {}).get("status")
            pt = RULES["perfectTimingSpEffect"]
            if pt["min"] <= parse_root(e["to"])[1] <= pt["max"]:
                continue
            if st in ("SOURCE_ONLY", "NATIVE_DIFFERENT"):
                unique.append(f"{e['field']}→{e['to'].split(':')[1]}（{'源独有' if st == 'SOURCE_ONLY' else '与NR同号不同'}）")
        if unique:
            lines.append(f"| 特殊机制/固有效果 | {'; '.join(unique[:6])} | 完整移植并 NR 化；源没写说明的隐藏常驻效果也做成固有词条；按文案规范起独特名称并写效果说明 | |")
        lines.append(f"| 名称/文案 | {names.get(key, '未查到')} | 沿用源名；效果写进说明，不写百分比 | |")
        lines.append("")
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    Path(a.out).write_text("\n".join(lines), encoding="utf-8")
    print(f"PASS|design-sheet|objects={len(c['roots'])}|out={a.out}")


# ---------------------------------------------------------------------------
# assets: ER-format leftovers in new/changed HKX and FLVER members (assets.ps1, SoulsFormats)
# ---------------------------------------------------------------------------

# 内容寻址的门禁缓存全项目共用（）：memberlist、行为图 inspect、TAE 事件和选择器绑定都按输入字节的
# 哈希命名，同一份文件在哪个任务、哪个报告名下结果都一样。此前每个报告名各存一套（melee5 一处 assets／-complete／-final
# 三套各 520 MB，Work 里这类缓存共 14 GiB）。default-hks、model、physical、cancel、pose 缓存里有固定名字的文件，仍放报告旁边。
# 用到共享目录的那一段加跨进程锁（两个会话同时跑 assets 时排队），并删掉 7 天前生成的条目。
ASSET_CACHE = TOOL / "cache/assets"
ASSET_CACHE_DAYS = 7
_CACHE_GROUPS = {"events", "events-before", "anim-name-imports"}


def _prune_asset_cache(root: Path) -> None:
    import shutil, time
    cutoff = time.time() - ASSET_CACHE_DAYS * 86400
    entries = []
    for e in root.iterdir():
        if e.name == ".lock":
            continue
        entries += list(e.iterdir()) if e.is_dir() and e.name in _CACHE_GROUPS else [e]
    for e in entries:
        try:
            newest = e.stat().st_mtime if e.is_file() else max(
                [e.stat().st_mtime] + [Path(dp, f).stat().st_mtime for dp, _, fs in os.walk(e) for f in fs])
            if newest < cutoff:
                shutil.rmtree(e, ignore_errors=True) if e.is_dir() else e.unlink()
        except OSError:
            pass


class shared_asset_cache:
    def __init__(self, root: Path | None = None):
        self.root = root if root is not None else ASSET_CACHE

    def __enter__(self) -> Path:
        import msvcrt, time
        self.root.mkdir(parents=True, exist_ok=True)
        self.fh = open(self.root / ".lock", "a+b")
        while True:
            try:
                self.fh.seek(0)
                msvcrt.locking(self.fh.fileno(), msvcrt.LK_NBLCK, 1)
                break
            except OSError:
                time.sleep(2)
        _prune_asset_cache(self.root)
        return self.root

    def __exit__(self, *exc) -> None:
        import msvcrt
        self.fh.seek(0)
        msvcrt.locking(self.fh.fileno(), msvcrt.LK_UNLCK, 1)
        self.fh.close()


def cmd_assets(a) -> None:
    import shutil
    pwsh = shutil.which("pwsh") or str(Path(os.environ.get("LOCALAPPDATA", "")) / "Microsoft/WindowsApps/pwsh.exe")
    base = a.base or str(default_target_overlay())
    cmd = [pwsh, "-NoProfile", "-File", str(TOOL / "assets.ps1"), "-Candidate", str(Path(a.candidate).resolve()),
           "-Out", str(Path(a.out).resolve())]
    if base != "-":
        cmd += ["-Base", str(Path(base).resolve())]
    if getattr(a, "native_sfx_texture_profile", None):
        cmd += ["-NativeSfxTextureProfile", str(proj(a.native_sfx_texture_profile).resolve())]
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    r = subprocess.run(cmd, text=True, encoding="utf-8", capture_output=True)
    if not Path(a.out).exists():
        sys.exit(f"assets.ps1 failed: {r.stderr.strip()}")
    result = load_json(a.out)
    import parts_member_collisions
    parts_audit = parts_member_collisions.audit(a.candidate, base,
        getattr(a, 'parts_view', None), getattr(a, 'parts_member_cache', None))
    result.setdefault('items', []).extend(parts_audit.pop('items'))
    result['partsMemberAudit'] = parts_audit
    from port_gates import asset_gates
    import tae_toughness_refs
    cache_root = getattr(a, 'asset_cache', None)
    cache_lock = shared_asset_cache(Path(cache_root).resolve() if cache_root else None)
    cache = cache_lock.__enter__()
    try:
        toughness_items = tae_toughness_refs.audit(sys.modules[__name__], a.candidate, base, cache)
    except Exception as error:
        toughness_items = [{'level': 'FAIL', 'check': 'tae-toughness-reference',
            'object': 'chr/c0000.anibnd.dcx', 'message': str(error)}]
    result.setdefault('items', []).extend(toughness_items)
    result['taeToughnessAudit'] = {
        'status': 'FAIL' if any(x['level'] == 'FAIL' for x in toughness_items) else 'PASS',
        'checkCount': len(toughness_items)}
    if 'route-chain' not in a.skip:
        import route_chain
        try:
            route_items = route_chain.audit(sys.modules[__name__], a.candidate, base, cache)
        except Exception as error:
            route_items = [{'level': 'FAIL', 'check': 'route-chain', 'object': 'chr/c0000.behbnd.dcx', 'message': str(error)}]
        result.setdefault('items', []).extend(route_items)
        result['routeChainAudit'] = {'status': 'FAIL' if any(x['level'] == 'FAIL' for x in route_items) else 'PASS',
            'checkCount': len(route_items)}
    if 'port-refs' not in a.skip:
        import port_refs
        try:
            ref_items = port_refs.audit(sys.modules[__name__], a.candidate, base)
        except Exception as error:
            ref_items = [{'level': 'FAIL', 'check': 'port-refs', 'object': '-', 'message': str(error)}]
        result.setdefault('items', []).extend(ref_items)
    import tae_shot_dummy
    try:
        shot_items = tae_shot_dummy.audit(sys.modules[__name__], a.candidate, base, cache)
    except Exception as error:
        shot_items = [{'level': 'FAIL', 'check': 'tae-shot-dummy-zero',
            'object': 'chr/c0000.anibnd.dcx', 'message': str(error)}]
    result.setdefault('items', []).extend(shot_items)
    try:
        result.setdefault('items', []).extend(asset_gates(sys.modules[__name__], a.candidate, base,
            cache, getattr(a, 'skip', []), strict_changed_nodes=True))
    finally:
        cache_lock.__exit__(None, None, None)
    import hks_default_checks
    hks_evidence = Path(a.out).with_name(Path(a.out).stem + '-default-hks.json')
    try:
        hks_result = hks_default_checks.audit(sys.modules[__name__], a.candidate, base,
            Path(a.out).parent / (Path(a.out).stem + '-default-hks-cache'), getattr(a, 'hks_dispatch_profile', None))
    except Exception as error:
        hks_result = {'status': 'FAIL', 'items': [{'level': 'FAIL', 'check': 'hks-default-gates', 'message': str(error)}]}
    write_json(hks_evidence, hks_result)
    result['hksDefaultAudit'] = {'status': hks_result['status'], 'evidence': str(hks_evidence)}
    result.setdefault('items', []).extend(hks_result['items'])
    if getattr(a, 'source_animation_profile', None):
        import source_animation_physical
        profile = proj(a.source_animation_profile).resolve()
        try:
            physical_items = source_animation_physical.audit(sys.modules[__name__], a.candidate, base,
                profile, Path(a.out).parent / (Path(a.out).stem + '-physical-cache'))
        except Exception as error:
            physical_items = [{'level': 'FAIL', 'check': 'anim-source-physical',
                'object': str(profile), 'message': str(error)}]
        result['items'].extend(physical_items)
        result['sourceAnimationPhysicalAudit'] = {
            'status': 'FAIL' if any(x['level'] == 'FAIL' for x in physical_items) else 'PASS',
            'profile': str(profile), 'checkCount': len(physical_items)}
    if getattr(a, 'action_cancel_profile', None):
        import action_cancel_phase
        profile = proj(a.action_cancel_profile).resolve()
        try:
            cancel_items = action_cancel_phase.audit(sys.modules[__name__], a.candidate, base,
                profile, Path(a.out).parent / (Path(a.out).stem + '-cancel-cache'))
        except Exception as error:
            cancel_items = [{'level': 'FAIL', 'check': 'action-cancel-phase',
                'object': str(profile), 'message': str(error)}]
        result['items'].extend(cancel_items)
        result['actionCancelPhaseAudit'] = {
            'status': 'FAIL' if any(x['level'] == 'FAIL' for x in cancel_items) else 'PASS',
            'profile': str(profile), 'checkCount': len(cancel_items)}
    if getattr(a, 'native_pose_profile', None):
        import native_pose_contract
        profile = proj(a.native_pose_profile).resolve()
        try:
            pose_items = native_pose_contract.audit(sys.modules[__name__], a.candidate, base,
                profile, Path(a.out).parent / (Path(a.out).stem + '-pose-cache'))
        except Exception as error:
            pose_items = [{'level': 'FAIL', 'check': 'native-pose-contract',
                'object': str(profile), 'message': str(error)}]
        result['items'].extend(pose_items)
        result['nativePoseAudit'] = {
            'status': 'FAIL' if any(x['level'] == 'FAIL' for x in pose_items) else 'PASS',
            'profile': str(profile), 'checkCount': len(pose_items)}
    if getattr(a, 'source_effect_display_profile', None):
        import source_effect_display
        profile = proj(a.source_effect_display_profile).resolve()
        evidence = Path(a.out).resolve().with_name(Path(a.out).stem + '-source-effect-display.json')
        try:
            details = source_effect_display.audit(a.candidate, profile,
                Path(a.out).parent / (Path(a.out).stem + '-source-effect-display-cache'))
        except Exception as error:
            details = {'status': 'FAIL', 'errors': [str(error)], 'failureCount': 1}
        write_json(evidence, details)
        failed = details.get('status') != 'PASS'
        result['sourceEffectDisplayAudit'] = {'status': 'FAIL' if failed else 'PASS',
            'profile': str(profile), 'evidence': str(evidence), 'caseCount': details.get('caseCount'),
            'failureCount': details.get('failureCount')}
        if failed:
            result['items'].append({'level': 'FAIL', 'check': 'source-effect-display',
                'object': 'shader/shaderbdle.shaderbdlebnd.dcx',
                'message': '; '.join(details.get('errors', [])) or 'Source display ABI differs'})
    skip = set(getattr(a, 'skip', []) or [])
    if not {'model-absorp-bind', 'model-dummy-parity'} <= skip:
        import model_gates
        try:
            model_items = model_gates.audit(sys.modules[__name__], a.candidate, base,
                Path(a.out).parent / (Path(a.out).stem + '-model-cache'), skip, getattr(a, 'source_parts', None))
        except Exception as error:
            model_items = [{'level': 'FAIL', 'check': 'model-gates', 'object': 'parts', 'message': str(error)}]
        result['items'].extend(model_items)
    if 'twist-bone-range' not in skip:
        import twist_bone_range
        try:
            twist_items = twist_bone_range.audit(sys.modules[__name__], a.candidate, base,
                Path(a.out).parent / (Path(a.out).stem + '-twist-cache'))
        except Exception as error:
            twist_items = [{'level': 'FAIL', 'check': 'twist-bone-range', 'object': 'chr', 'message': str(error)}]
        result['items'].extend(twist_items)
    if any(x.get('level') == 'FAIL' for x in result['items']): result['result'] = 'FAIL'
    write_json(a.out, result)
    if a.hks_dispatch_profile:
        audit_tool = PROJECT / "tools/HksSemanticAdapter/SourceDispatchAudit.py"
        from port_gates import effective_file
        source = effective_file([Path(a.candidate)] + ([Path(base)] if base != '-' else [])
                                + [default_target_overlay()], 'action/script/c0000.hks')
        if source is None:
            source = Path(a.candidate).resolve() / 'action/script/c0000.hks'
        profile = proj(a.hks_dispatch_profile).resolve()
        evidence = Path(a.out).resolve().with_name(Path(a.out).stem + "-hks-dispatch.json")
        # A fresh temporary report prevents an earlier PASS from surviving a
        # rejected profile or an unavailable source/helper in this invocation.
        with tempfile.TemporaryDirectory(prefix="portkit-hks-dispatch-") as td:
            audit_report = Path(td) / "dispatch.json"
            audit = subprocess.run([sys.executable, "-X", "utf8", str(audit_tool),
                                    "--source", str(source), "--profile", str(profile),
                                    "--report", str(audit_report)],
                                   text=True, encoding="utf-8", capture_output=True)
            details = load_json(audit_report) if audit_report.exists() else {
                "status": "FAIL", "source": str(source), "profile": str(profile),
                "error": audit.stderr.strip() or audit.stdout.strip() or "Dispatch audit produced no report"}
        failed = audit.returncode != 0 or details.get("status") != "PASS"
        write_json(evidence, details)
        result["hksDispatchAudit"] = {"status": "FAIL" if failed else "PASS",
                                      "profile": str(profile), "evidence": str(evidence),
                                      "caseCount": details.get("caseCount"),
                                      "failureCount": details.get("failureCount")}
        if failed:
            result.setdefault("items", []).append({"level": "FAIL", "check": "hks-dispatch",
                "object": "action/script/c0000.hks",
                "message": details.get("error") or f"Source callback dispatch differs in {details.get('failureCount')} of {details.get('caseCount')} cases; see {evidence}"})
            result["result"] = "FAIL"
        write_json(a.out, result)
        fails = sum(x.get("level") == "FAIL" for x in result.get("items", []))
        warns = sum(x.get("level") == "WARN" for x in result.get("items", []))
        print(f"{result['result']}|assets|FAIL={fails}|WARN={warns}|scanned={result.get('scannedMembers')}|hks-dispatch={result['hksDispatchAudit']['status']}|out={a.out}")
    if getattr(a, "tae_followup_profile", None):
        profile = proj(a.tae_followup_profile).resolve()
        evidence = Path(a.out).resolve().with_name(Path(a.out).stem + "-tae-followup.json")
        with tempfile.TemporaryDirectory(prefix="portkit-tae-followup-") as td:
            report = Path(td) / "windows.json"
            audited = subprocess.run([pwsh, "-NoProfile", "-File", str(TOOL / "tae_followup_windows.ps1"),
                "-CandidateRoot", str(Path(a.candidate).resolve()), "-ProfilePath", str(profile),
                "-ReportPath", str(report)], text=True, encoding="utf-8", capture_output=True)
            details = load_json(report) if report.exists() else {"status": "FAIL", "errors": [audited.stderr.strip() or "No followup report"]}
        failed = audited.returncode != 0 or details.get("status") != "PASS"
        write_json(evidence, details)
        result["taeFollowupAudit"] = {"status": "FAIL" if failed else "PASS", "profile": str(profile), "evidence": str(evidence), "checkCount": len(details.get("checks", []))}
        if failed:
            result.setdefault("items", []).append({"level": "FAIL", "check": "tae-followup-windows",
                "object": "chr/c0000.anibnd.dcx", "message": "; ".join(details.get("errors", [])) or "Followup window audit failed"})
            result["result"] = "FAIL"
        write_json(a.out, result)
        fails = sum(x.get("level") == "FAIL" for x in result.get("items", []))
        warns = sum(x.get("level") == "WARN" for x in result.get("items", []))
        print(f"{result['result']}|assets|FAIL={fails}|WARN={warns}|scanned={result.get('scannedMembers')}|tae-followup={result['taeFollowupAudit']['status']}|out={a.out}")
    if getattr(a, "tae_event_group_profile", None):
        profile = proj(a.tae_event_group_profile).resolve()
        evidence = Path(a.out).resolve().with_name(Path(a.out).stem + "-tae-event-groups.json")
        with tempfile.TemporaryDirectory(prefix="portkit-tae-event-groups-") as td:
            report = Path(td) / "groups.json"
            audited = subprocess.run([pwsh, "-NoProfile", "-File", str(TOOL / "tae_event_group_preservation.ps1"),
                "-CandidateRoot", str(Path(a.candidate).resolve()), "-ProfilePath", str(profile),
                "-ReportPath", str(report)], text=True, encoding="utf-8", capture_output=True)
            details = load_json(report) if report.exists() else {"status": "FAIL", "errors": [audited.stderr.strip() or "No event-group report"]}
        failed = audited.returncode != 0 or details.get("status") != "PASS"
        write_json(evidence, details)
        result["taeEventGroupAudit"] = {"status": "FAIL" if failed else "PASS", "profile": str(profile), "evidence": str(evidence), "checkCount": len(details.get("checks", []))}
        if failed:
            result.setdefault("items", []).append({"level": "FAIL", "check": "tae-event-group-preservation",
                "object": "chr/c0000.anibnd.dcx", "message": "; ".join(details.get("errors", [])) or "Event-group audit failed"})
            result["result"] = "FAIL"
        write_json(a.out, result)
        print(f"{result['result']}|assets|tae-event-groups={result['taeEventGroupAudit']['status']}|out={a.out}")
    if getattr(a, "charged_affix_profile", None):
        profile = proj(a.charged_affix_profile).resolve()
        evidence = Path(a.out).resolve().with_name(Path(a.out).stem + "-charged-affixes.json")
        with tempfile.TemporaryDirectory(prefix="portkit-charged-affixes-") as td:
            report = Path(td) / "affixes.json"
            audited = subprocess.run([pwsh, "-NoProfile", "-File", str(TOOL / "charged_affix_actions.ps1"),
                "-CandidateRoot", str(Path(a.candidate).resolve()), "-ProfilePath", str(profile),
                "-ReportPath", str(report)], text=True, encoding="utf-8", capture_output=True)
            details = load_json(report) if report.exists() else {"status": "FAIL", "errors": [audited.stderr.strip() or "No charged affix report"]}
        failed = audited.returncode != 0 or details.get("status") != "PASS"
        write_json(evidence, details)
        result["chargedAffixAudit"] = {"status": "FAIL" if failed else "PASS", "profile": str(profile), "evidence": str(evidence), "checkCount": len(details.get("checks", []))}
        if failed:
            result.setdefault("items", []).append({"level": "FAIL", "check": "charged-affix-actions",
                "object": "chr/c0000.anibnd.dcx", "message": "; ".join(details.get("errors", [])) or "Charged affix audit failed"})
            result["result"] = "FAIL"
        write_json(a.out, result)
        print(f"{result['result']}|assets|charged-affixes={result['chargedAffixAudit']['status']}|out={a.out}")
    if not any(getattr(a,k,None) for k in ('hks_dispatch_profile','tae_followup_profile','tae_event_group_profile','charged_affix_profile')):
        fails=sum(x.get('level')=='FAIL' for x in result.get('items',[]))
        warns=sum(x.get('level')=='WARN' for x in result.get('items',[]))
        print(f"{result['result']}|assets|FAIL={fails}|WARN={warns}|scanned={result.get('scannedMembers')}|out={a.out}")
    sys.exit(1 if result["result"] == "FAIL" else 0)


# ---------------------------------------------------------------------------

def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)

    s = sub.add_parser("schema")
    s.add_argument("--game", choices=["er", "nr", "both"], default="both")
    s.set_defaults(fn=cmd_schema)

    s = sub.add_parser("closure")
    s.add_argument("--root", action="append", required=True, help="Param:Id, repeatable (e.g. Magic:5610)")
    s.add_argument("--game", default="er")
    s.add_argument("--regulation", help="source regulation (default: ERR catalog contentSource)")
    s.add_argument("--target-game", default="nr")
    s.add_argument("--target-regulation", help="target regulation (default: current operational overlay)")
    s.add_argument("--no-target", action="store_true")
    s.add_argument("--depth", type=int, default=12)
    s.add_argument("--no-expand", action="append", default=[], help="Param name whose rows are listed but not followed")
    s.add_argument("--cells", action="store_true", help="embed full source cells")
    s.add_argument("--out", required=True)
    s.set_defaults(fn=cmd_closure)

    s = sub.add_parser("idmap-init")
    s.add_argument("--closure", required=True)
    s.add_argument("--out", required=True)
    s.add_argument("--force", action="store_true")
    s.set_defaults(fn=cmd_idmap_init)

    s = sub.add_parser("check")
    s.add_argument("--candidate", required=True, help="candidate regulation.bin")
    s.add_argument("--base", help="base regulation (default: current operational overlay)")
    s.add_argument("--game", default="nr")
    s.add_argument("--object", action="append", required=True, help="target Param:Id of each ported object")
    s.add_argument("--closure", help="source closure.json (enables leak/cost checks)")
    s.add_argument("--idmap", help="idmap.json")
    s.add_argument("--sync-plan", help="confirmed sync-diff JSON; validates intrinsic and native buildup requirements")
    s.add_argument("--attack-links", help="hash-bound TAE direct weapon attack-link manifest; checks Judge/Behavior/Atk closure")
    s.add_argument("--constant-route-profile", help="hash-bound per-hand constant CMSG route recipe, actual HKS producer units and source transcode inputs")
    s.add_argument("--attack-state-profile", help="actual conditional attack producer apply/refresh/clear/ineligible cases; known Avionette lifecycle runs automatically")
    s.add_argument("--ground-impact-profile", help="explicit terrain-only arrow/instant-impact contract; checks only selected closure rows")
    s.add_argument("--spell-emission-profile", help="hash-bound native spell constructor preservation and reachable damage contract")
    s.add_argument("--native-ailment-profile", help="hash-bound NR ailment identities, preserved hit slots, providers and explicit condition/bonus contract")
    s.add_argument("--weapon-emission-profile", help="hash-bound character weapon dummy and SpEffect/Behavior/Bullet emission contract")
    s.add_argument("--staged-homing-profile", help="explicit scatter/hover/seeking handoff, projectile count, owner direction and steering contract")
    s.add_argument("--weapon-route-profile", help="explicit weapon row route and preserved effect-slot contract; no automatic affinity grouping")
    s.add_argument("--charged-affix-behavior-profile", help="explicit conditional TAE judge -> ordinary/hero weapon variation -> Behavior/Bullet/self receiver bindings")
    s.add_argument("--cost-overrides", help='{"Magic:12010002":{"mp":6}} user-approved rebalances')
    s.add_argument("--numeric-source", help="vanilla ER regulation.bin: FP/stamina expected = its row of the same source ID (ratio rule for rows it lacks)")
    s.add_argument("--msg-dir", help="candidate msg/zhocn directory (default: <candidate dir>/msg/zhocn)")
    s.add_argument("--donor", action="append", default=[], help="Object=Donor, e.g. Magic:12010000=Magic:4000")
    s.add_argument("--depth", type=int, default=12)
    s.add_argument("--hks", help="candidate c0000.hks for hks-param-binding (default: effective file beside --candidate)")
    s.add_argument("--base-hks", help="frozen base c0000.hks for hks-param-binding (default: effective file beside --base)")
    s.add_argument("--skip", action="append", default=[],
                   help="skip a check for scoped tasks: acquisition, acquisition-pool, text, cost, icon, intrinsic, weapon-nr, hud-spell, "
                        "art-category, absorp-skeleton, copy-style, hks-param-binding, hit-ladder, ailment-shape, text-en, text-tw, text-ja, affinity-name, discovery")
    s.add_argument("--out", required=True)
    s.set_defaults(fn=cmd_check)

    s = sub.add_parser("design-sheet")
    s.add_argument("--closure", required=True)
    s.add_argument("--out", required=True)
    s.set_defaults(fn=cmd_design_sheet)

    s = sub.add_parser("check-hks", help="Fixed-arity calls and hot table-allocation source gate")
    s.add_argument("--source", required=True, help="UTF-8 c0000.hks source")
    s.add_argument("--base", help="frozen base HKS source")
    s.add_argument("--behbnd", help="effective candidate c0000.behbnd.dcx")
    s.add_argument("--nameid", help="effective action/variablenameid.txt")
    s.add_argument("--native-hks", help="native HKS call/event authority (default: pinned vanilla decompilation)")
    s.add_argument("--skip", action="append", default=[], help="exclude a scoped gate by name")
    s.add_argument("--out", required=True, help="Caller-owned JSON evidence path")
    s.set_defaults(fn=lambda a: sys.exit(__import__("hks_allocation").run(a.source, a.out, a.base, a.behbnd, a.nameid, a.native_hks, a.skip)))

    s = sub.add_parser("assets")
    s.add_argument("--skip", action="append", default=[], help="exclude anim-clip-exists, anim-name-encoding, nameid-collision, model-absorp-bind, model-dummy-parity or twist-bone-range for scoped work")
    s.add_argument("--candidate", required=True, help="candidate overlay directory")
    s.add_argument("--parts-view", help="additional effective parts view below candidate/base for member collision checks")
    s.add_argument("--source-parts", help="source mod parts directory searched before ERR/ER for model-dummy-parity (ERTE and other non-ERR sources)")
    s.add_argument("--parts-member-cache", help="persistent parts member index directory (default: PortKit/cache/parts-members)")
    s.add_argument("--asset-cache", help="isolated asset decode cache for concurrent tasks; all normal gates remain enabled")
    s.add_argument("--base", help="frozen base overlay; only new/changed members are scanned ('-' = scan all)")
    s.add_argument("--hks-dispatch-profile", help="hash-bound SourceDispatchAudit profile; required for changed dispatch functions not covered by built-in contracts")
    s.add_argument("--tae-followup-profile", help="exact marker/input-permission coverage profile; required audit when supplied")
    s.add_argument("--tae-event-group-profile", help="source-bound nonvisual TAE event and group preservation profile; required audit when supplied")
    s.add_argument("--charged-affix-profile", help="explicit native charged affix emission events, timing and multiplicity; required audit when supplied")
    s.add_argument("--source-animation-profile", help="hash-bound source TAE ImportsHKX and exact source stages or verified recovery derivatives")
    s.add_argument("--native-pose-profile", help="hash-bound selected native leg pose events, timing, group metadata and owner multiplicity")
    s.add_argument("--action-cancel-profile", help="protected attack identities and earliest Type0/Type300 input-cancel phase with required post-strike coverage")
    s.add_argument("--native-sfx-texture-profile", help="pinned native NR SFX models with exact inverse-proven material texture-path changes only")
    s.add_argument("--source-effect-display-profile", help="opt-in actual private source VFX identity, transparency, clipping and optional typed matrix-clock producer contract")
    s.add_argument("--out", required=True)
    s.set_defaults(fn=cmd_assets)

    for command in ("sync-diff", "idmap-recover"):
        s = sub.add_parser(command)
        s.add_argument("--root", action="append", default=[], help="EquipParamWeapon:sourceId, repeatable")
        s.add_argument("--category", help="exact weapon category from Catalogs/ERR, e.g. 曲剑")
        s.add_argument("--catalog", default="Catalogs/ERR/catalog.json")
        s.add_argument("--regulation", help="ERR source; must match catalog source identity")
        s.add_argument("--target-regulation", help="actual target, default: current operational package")
        s.add_argument("--idmap", help="explicit task mapping supplement; conflicting claims remain gaps")
        s.add_argument("--depth", type=int, default=24, help="full sync graph depth; truncation is reported")
        s.add_argument("--out", required=True, help="JSON path; sync-diff also writes Markdown and closure/idmap")
        if command == "sync-diff":
            s.set_defaults(fn=lambda a: __import__("sync").cmd_sync_diff(a, sys.modules[__name__]))
        else:
            s.set_defaults(fn=lambda a: __import__("sync").cmd_idmap_recover(a, sys.modules[__name__]))

    a = ap.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
