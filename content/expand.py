"""Expand an effect recipe using local inputs. No source data is overwritten."""
import argparse
from hashlib import sha256
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent


def load(path):
    return path.read_text(encoding="utf-8-sig")


def digest(value):
    text = json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(",", ":"))
    return sha256(text.encode()).hexdigest()


def apply_edits(values, edits):
    out = list(values)
    limit = len(out)
    for index, size, replacement in edits:
        if not (0 <= index <= index + size <= limit):
            raise ValueError(f"Invalid edit at {index}")
        out[index:index + size] = replacement
        limit = index
    return out


def edit_event(event, patch):
    if event["id"] != patch["event"] or digest(event) != patch["match"]:
        raise ValueError(f"Event mismatch {patch['event']}")
    event = event.copy()
    for key in ("instructions", "parameters"):
        if key in patch:
            event[key] = apply_edits(event[key], patch[key])
    if "rest" in patch:
        event["rest"] = patch["rest"]
    return event


def edit_script(fragment, patch):
    """For a change to an existing function or call site, supply its exact previous text."""
    if "source" in patch:
        return patch["source"]
    if patch["kind"] == "global":
        return patch["value"]
    fragment = fragment.replace("\r\n", "\n").replace("\r", "\n")
    if sha256(fragment.encode()).hexdigest() != patch["match"]:
        raise ValueError(f"HKS input mismatch for {patch['name']}")
    return "\n".join(apply_edits(fragment.split("\n"), patch["edits"]))


def param_plan(rows, marker=None):
    """Return ordered sparse edits. Read the named source before writing a clone."""
    for row in rows:
        out = {"table": row["table"], "rowId": row["id"], "occurrence": row.get("occurrence", 0)}
        if row.get("remove"):
            out.update(operation="removeMatching", selector=row["match"], selectorSha256=row["selectorSha256"])
        elif "copy" in row:
            changes = row["set"]
            if row.get("reference"):
                if not marker:
                    raise ValueError("Supply --marker with the local marker template")
                changes = {**marker, **changes}
            out.update(operation="cloneMatching", sourceTable=row.get("sourceTable", row["table"]),
                       sourceRowId=row["copy"], sourceOccurrence=row.get("sourceOccurrence", 0),
                       sourceSelector=row.get("sourceMatch", {}), overrides=changes)
            if row.get("duplicate"):
                out["allowDuplicateTargetId"] = True
            if row.get("afterGroup"):
                out["insertion"] = "after-target-id-group"
        elif "create" in row:
            out.update(operation="added", afterFields=row["create"])
        else:
            out.update(operation="modified", fields=[{"field": k, "after": v} for k, v in row["set"].items()])
            if "match" in row:
                out["selector"] = row["match"]
        if "name" in row or "rename" in row:
            out["afterName"] = row.get("name", row.get("rename"))
        yield out


def expand(data, output, marker=None):
    result = {}
    if "params" in data:
        result["params"] = list(param_plan(data["params"], marker))
    if "text" in data:
        result["messages"] = [dict(path=path, row=row, occurrence=occ, text=text, members=members)
                              for path, row, occ, text, members in data["text"]]
    for key in ("events", "actions", "names", "icons", "hks"):
        if key in data:
            result[key] = data[key]
    output.mkdir(parents=True, exist_ok=False)
    for key, rows in result.items():
        (output / (key + ".json")).write_text(json.dumps(rows, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("recipe", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--marker", type=Path, help="Local marker field dictionary, or a PortKit marker catalog")
    args = parser.parse_args()
    marker = json.loads(load(args.marker)) if args.marker else {}
    if "reference" in marker:
        marker = marker["reference"]["cells"]
    data = json.loads(load(args.recipe))
    if isinstance(data, list):
        for i, name in enumerate(data, 1):
            expand(json.loads(load(args.recipe.parent / name)), args.output / f"{i:03d}-{Path(name).stem}", marker)
    else:
        expand(data, args.output, marker)


if __name__ == "__main__":
    main()
