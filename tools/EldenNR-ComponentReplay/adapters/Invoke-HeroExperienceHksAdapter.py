from __future__ import annotations

import argparse
import hashlib
import json
import re
from pathlib import Path


FOOKSHOT_FUNCTIONS = [
    "FookShotMove_onUpdate",
    "FookShotMoveBreak_onUpdate",
    "FookShotPull_onUpdate",
    "AirFookShotMove_onUpdate",
    "AirFookShotPull_onUpdate",
]
REVENANT_FUNCTIONS = [
    "NUM_ExecFunc_Revenant_SprSumTarget",
    "RoguelikeRevenantUltimateReset",
    "RoguelikeRevenantUltimateRestorePreviousFamily",
    "RoguelikeRevenantUltimateRequestReturn",
    "RoguelikeRevenantUltimateUpdate",
]
GUARD_START = "    -- Guard Counters \n"
GUARD_END = "\n\n    if env(GetSpEffectID, 100630) == TRUE and ExecFallAttack() == TRUE then"
GLOBALS_BLOCK = """-- HERO EXPERIENCE SPLIT: REVENANT RUNTIME STATE BEGIN
ROGUE_REV_ULT_ACTIVE = 0
ROGUE_REV_CLEANUP_STATE = 0
ROGUE_REV_CLEANUP_TIMER = 0
ROGUE_REV_PRE_HELEN = 0
ROGUE_REV_PRE_FREDERICK = 0
ROGUE_REV_PRE_SEBASTIAN = 0
-- HERO EXPERIENCE SPLIT: REVENANT RUNTIME STATE END
"""
UPDATE_CALLS = "    NUM_ExecFunc_Revenant_SprSumTarget()\n    RoguelikeRevenantUltimateUpdate()\n"


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def read_hks(path: Path) -> str:
    return path.read_text(encoding="utf-8-sig").replace("\r\n", "\n").replace("\r", "\n")


def function_slices(text: str) -> dict[str, tuple[int, int, str]]:
    matches = list(re.finditer(r"^function\s+([A-Za-z0-9_:.]+)\s*\(", text, re.MULTILINE))
    result: dict[str, tuple[int, int, str]] = {}
    for index, match in enumerate(matches):
        start = match.start()
        end = matches[index + 1].start() if index + 1 < len(matches) else len(text)
        while end > start and text[end - 1] in "\r\n":
            end -= 1
        result[match.group(1)] = (start, end, text[start:end])
    return result


def function_map(text: str) -> dict[str, str]:
    return {name: body for name, (_, _, body) in function_slices(text).items()}


def replace_function(text: str, name: str, new_body: str) -> str:
    functions = function_slices(text)
    if name not in functions:
        raise RuntimeError(f"target function is missing: {name}")
    start, end, _ = functions[name]
    return text[:start] + new_body.rstrip("\r\n") + text[end:]


def extract_guard_block(exec_attack: str, label: str) -> str:
    if exec_attack.count(GUARD_START) != 1:
        raise RuntimeError(f"{label}: guard start count={exec_attack.count(GUARD_START)}")
    start = exec_attack.index(GUARD_START)
    try:
        end = exec_attack.index(GUARD_END, start)
    except ValueError as exc:
        raise RuntimeError(f"{label}: guard end marker missing") from exc
    return exec_attack[start:end]


def verify_source(path: Path, expected: str, label: str) -> None:
    actual = sha256(path)
    if actual.lower() != expected.lower():
        raise RuntimeError(f"{label} SHA-256 mismatch: {actual}")


def merge(args: argparse.Namespace) -> dict[str, object]:
    target_root = Path(args.target_root).resolve()
    target_overlay = target_root / "overlay" if (target_root / "overlay").is_dir() else target_root
    output_root = Path(args.output_root).resolve()
    owner = Path("action/script/c0000.hks")
    destination = output_root / owner
    current_path = destination if destination.is_file() else target_overlay / owner

    base_path = Path(args.base).resolve()
    v37_path = Path(args.v37).resolve()
    v103_path = Path(args.v103).resolve()
    accepted_path = Path(args.accepted).resolve()
    for path in (current_path, base_path, v37_path, v103_path, accepted_path):
        if not path.is_file():
            raise RuntimeError(f"required HKS input is missing: {path}")
    verify_source(base_path, args.base_sha256, "base HKS")
    verify_source(v37_path, args.v37_sha256, "V37 HKS")
    verify_source(v103_path, args.v103_sha256, "V103 HKS")
    verify_source(accepted_path, args.accepted_sha256, "accepted HKS")

    base = read_hks(base_path)
    v37 = read_hks(v37_path)
    v103 = read_hks(v103_path)
    text = read_hks(current_path)
    base_functions = function_map(base)
    v37_functions = function_map(v37)
    v103_functions = function_map(v103)
    applied: list[str] = []
    already: list[str] = []

    base_exec = base_functions["ExecAttack"]
    accepted_exec = v37_functions["ExecAttack"]
    current_exec = function_map(text)["ExecAttack"]
    base_guard = extract_guard_block(base_exec, "base ExecAttack")
    accepted_guard = extract_guard_block(accepted_exec, "V37 ExecAttack")
    current_guard = extract_guard_block(current_exec, "target ExecAttack")
    if current_guard == accepted_guard:
        already.append("ExecAttack/Guard Counters")
    elif current_guard == base_guard:
        text = replace_function(text, "ExecAttack", current_exec.replace(base_guard, accepted_guard, 1))
        applied.append("ExecAttack/Guard Counters")
    else:
        raise RuntimeError("STOP_NARROW_SCOPE: target Guard Counters branch differs from both base and accepted semantics")

    for name in FOOKSHOT_FUNCTIONS:
        current = function_map(text).get(name)
        before = base_functions.get(name)
        accepted = v37_functions.get(name)
        if accepted is None or before is None or current is None:
            raise RuntimeError(f"STOP_NARROW_SCOPE: incomplete Wylder function authority: {name}")
        if current == accepted:
            already.append(name)
        elif current == before:
            text = replace_function(text, name, accepted)
            applied.append(name)
        else:
            raise RuntimeError(f"STOP_NARROW_SCOPE: target function differs from both base and accepted semantics: {name}")

    missing_helpers: list[str] = []
    for name in REVENANT_FUNCTIONS:
        accepted = v103_functions.get(name)
        if accepted is None:
            raise RuntimeError(f"V103 helper is missing: {name}")
        current = function_map(text).get(name)
        before = base_functions.get(name)
        if current == accepted:
            already.append(name)
        elif current is None and before is None:
            missing_helpers.append(accepted)
            applied.append(name)
        elif before is not None and current == before:
            text = replace_function(text, name, accepted)
            applied.append(name)
        else:
            raise RuntimeError(f"STOP_NARROW_SCOPE: target Revenant helper conflicts: {name}")

    begin_marker = "-- HERO EXPERIENCE SPLIT: REVENANT RUNTIME STATE BEGIN"
    end_marker = "-- HERO EXPERIENCE SPLIT: REVENANT RUNTIME STATE END"
    globals_present = text.count(GLOBALS_BLOCK)
    if globals_present == 1:
        already.append("Revenant runtime globals")
        helper_insert = "\n\n".join(block.rstrip() for block in missing_helpers)
        if helper_insert:
            marker = "function Update()"
            if text.count(marker) != 1:
                raise RuntimeError(f"Update marker count={text.count(marker)}")
            text = text.replace(marker, helper_insert + "\n\n" + marker, 1)
    elif globals_present == 0 and begin_marker not in text and end_marker not in text:
        marker = "function Update()"
        if text.count(marker) != 1:
            raise RuntimeError(f"Update marker count={text.count(marker)}")
        helper_insert = "\n\n".join(block.rstrip() for block in missing_helpers)
        insert_block = GLOBALS_BLOCK + "\n" + helper_insert + "\n\n"
        text = text.replace(marker, insert_block + marker, 1)
        applied.append("Revenant runtime globals")
    else:
        raise RuntimeError("STOP_NARROW_SCOPE: target Revenant runtime globals are partial or duplicated")

    update = function_map(text)["Update"]
    header = "function Update()\n"
    if not update.startswith(header):
        raise RuntimeError("unexpected Update header")
    if update.count(UPDATE_CALLS) == 1:
        already.append("Update/Revenant calls")
    elif "NUM_ExecFunc_Revenant_SprSumTarget()" not in update and "RoguelikeRevenantUltimateUpdate()" not in update:
        update = update.replace(header, header + UPDATE_CALLS, 1)
        text = replace_function(text, "Update", update)
        applied.append("Update/Revenant calls")
    else:
        raise RuntimeError("STOP_NARROW_SCOPE: target Update has partial or conflicting Revenant calls")

    for forbidden in (
        "RoguelikeAbilityRequestSelfOrNearby", "RoguelikeAbilityPlayerLightningUpdate",
        "RoguelikeSupportCocktailUpdate", "RoguelikeV87OnNormalJumpStateActivate",
        "RoguelikeV87RotMonitorUpdate", "8974201", "8974210", "8974220",
        "8974230", "8974250", "8974640",
    ):
        if forbidden in text:
            raise RuntimeError(f"excluded ability token leaked into Hero Experience HKS: {forbidden}")
    if re.search(r"(?m)^(<<<<<<<|=======|>>>>>>>)", text):
        raise RuntimeError("HKS conflict marker remains")

    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text(text, encoding="utf-8", newline="\n")
    output_hash = sha256(destination)
    if sha256(current_path) == args.base_sha256.lower() and output_hash != args.accepted_sha256.lower():
        raise RuntimeError(f"exact Source Base replay mismatch: {output_hash}")
    return {
        "status": "APPLIED",
        "adapter": "hero-experience-hks-three-way",
        "input": str(current_path),
        "output": str(destination),
        "sha256": output_hash,
        "applied": applied,
        "alreadyApplied": already,
    }


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--target-root", required=True)
    parser.add_argument("--output-root", required=True)
    parser.add_argument("--base", required=True)
    parser.add_argument("--v37", required=True)
    parser.add_argument("--v103", required=True)
    parser.add_argument("--accepted", required=True)
    parser.add_argument("--base-sha256", required=True)
    parser.add_argument("--v37-sha256", required=True)
    parser.add_argument("--v103-sha256", required=True)
    parser.add_argument("--accepted-sha256", required=True)
    args = parser.parse_args()
    print(json.dumps(merge(args), ensure_ascii=False, separators=(",", ":")))


if __name__ == "__main__":
    main()
