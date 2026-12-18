#!/usr/bin/env python3
"""Fail-closed line-level three-way merge for shared c0000.hks owners."""

from __future__ import annotations

import argparse
import difflib
import hashlib
import json
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path


@dataclass(frozen=True)
class Edit:
    start: int
    end: int
    replacement: tuple[str, ...]
    side: str


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def normalized_lines(path: Path) -> list[str]:
    text = path.read_bytes().decode("utf-8-sig")
    return text.replace("\r\n", "\n").replace("\r", "\n").splitlines(keepends=True)


def edits(base: list[str], side: list[str], label: str) -> list[Edit]:
    result: list[Edit] = []
    for tag, i1, i2, j1, j2 in difflib.SequenceMatcher(None, base, side, autojunk=False).get_opcodes():
        if tag != "equal":
            result.append(Edit(i1, i2, tuple(side[j1:j2]), label))
    return result


def overlaps(left: Edit, right: Edit) -> bool:
    left_insert = left.start == left.end
    right_insert = right.start == right.end
    if left_insert and right_insert:
        return left.start == right.start
    if left_insert:
        return right.start < left.start < right.end
    if right_insert:
        return left.start < right.start < left.end
    return max(left.start, right.start) < min(left.end, right.end)


def merge_lines(base: list[str], component: list[str], target: list[str]) -> tuple[list[str], dict]:
    component_edits = edits(base, component, "component")
    target_edits = edits(base, target, "target")
    duplicates: set[Edit] = set()
    conflicts: list[dict] = []

    for component_edit in component_edits:
        for target_edit in target_edits:
            if not overlaps(component_edit, target_edit):
                continue
            if (
                component_edit.start == target_edit.start
                and component_edit.end == target_edit.end
                and component_edit.replacement == target_edit.replacement
            ):
                duplicates.add(component_edit)
                continue
            conflicts.append(
                {
                    "baseLines": [component_edit.start + 1, component_edit.end],
                    "componentReplacementLines": len(component_edit.replacement),
                    "targetBaseLines": [target_edit.start + 1, target_edit.end],
                    "targetReplacementLines": len(target_edit.replacement),
                }
            )

    if conflicts:
        raise RuntimeError(
            "STOP_NARROW_SCOPE: c0000.hks has overlapping target edits at the component-owned line ranges: "
            + json.dumps(conflicts, ensure_ascii=False)
        )

    combined = target_edits + [item for item in component_edits if item not in duplicates]
    # Non-overlapping edits may be safely applied from the end of the common base.
    combined.sort(key=lambda item: (item.start, item.end, 0 if item.side == "target" else 1), reverse=True)
    output = list(base)
    for item in combined:
        output[item.start : item.end] = item.replacement

    return output, {
        "componentEditCount": len(component_edits),
        "targetEditCount": len(target_edits),
        "alreadyAppliedEditCount": len(duplicates),
        "mergedEditCount": len(combined),
    }


def resolve_owner(root: Path, relative: Path) -> Path:
    overlay = root / "overlay"
    if overlay.is_dir():
        return overlay / relative
    return root / relative


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--target-root", required=True)
    parser.add_argument("--output-root", required=True)
    parser.add_argument("--base", required=True)
    parser.add_argument("--accepted", required=True)
    parser.add_argument("--base-sha256", required=True)
    parser.add_argument("--accepted-sha256", required=True)
    parser.add_argument("--parser", required=True)
    args = parser.parse_args()

    relative = Path("action/script/c0000.hks")
    target_root = Path(args.target_root).resolve()
    output_root = Path(args.output_root).resolve()
    base = Path(args.base).resolve()
    accepted = Path(args.accepted).resolve()
    parser_tool = Path(args.parser).resolve()
    current = output_root / relative
    if not current.is_file():
        current = resolve_owner(target_root, relative)
    for required in (base, accepted, current, parser_tool):
        if not required.is_file():
            raise FileNotFoundError(f"Required HKS replay input is missing: {required}")

    if sha256(base) != args.base_sha256.lower():
        raise RuntimeError("HKS base hash mismatch.")
    if sha256(accepted) != args.accepted_sha256.lower():
        raise RuntimeError("HKS accepted hash mismatch.")

    destination = output_root / relative
    destination.parent.mkdir(parents=True, exist_ok=True)
    current_hash = sha256(current)
    merge_report: dict
    if current_hash == args.accepted_sha256.lower():
        destination.write_bytes(current.read_bytes())
        merge_report = {"mode": "already-applied", "componentEditCount": 0, "targetEditCount": 0}
    elif current_hash == args.base_sha256.lower():
        # Preserve the byte-exact accepted artifact on the exact declared Source Base.
        destination.write_bytes(accepted.read_bytes())
        merge_report = {"mode": "exact-source-fast-path", "componentEditCount": len(edits(normalized_lines(base), normalized_lines(accepted), "component")), "targetEditCount": 0}
    else:
        base_lines = normalized_lines(base)
        accepted_lines = normalized_lines(accepted)
        target_lines = normalized_lines(current)
        merged, details = merge_lines(base_lines, accepted_lines, target_lines)
        target_bytes = current.read_bytes()
        newline = "\r\n" if b"\r\n" in target_bytes else "\n"
        text = "".join(merged).replace("\n", newline)
        destination.write_bytes(text.encode("utf-8"))
        merge_report = {"mode": "three-way", **details}

    report_root = output_root / ".replay-work" / "malenia-hks"
    report_root.mkdir(parents=True, exist_ok=True)
    parse_report = report_root / "parse.json"
    process = subprocess.run(
        [sys.executable, str(parser_tool), "parse", "--input", str(destination), "--output", str(parse_report), "--version", "1.3.3.0"],
        capture_output=True,
        text=True,
        encoding="utf-8",
    )
    if process.returncode != 0:
        raise RuntimeError(f"HKS semantic parse failed: {process.stderr or process.stdout}")
    parsed = json.loads(parse_report.read_text(encoding="utf-8-sig"))
    if parsed.get("status") != "PASS":
        raise RuntimeError(f"HKS semantic parse did not pass: {parsed.get('status')}")

    report = {
        "status": "APPLIED",
        "adapter": "HKS three-way",
        "owner": relative.as_posix(),
        "input": str(current),
        "output": str(destination),
        "outputSha256": sha256(destination),
        "merge": merge_report,
        "parseStatus": parsed.get("status"),
        "conflictPolicy": "STOP_NARROW_SCOPE",
    }
    (report_root / "report.json").write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, ensure_ascii=False, separators=(",", ":")))
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:  # keep the contract process error concise and actionable
        print(str(exc), file=sys.stderr)
        raise SystemExit(1)
