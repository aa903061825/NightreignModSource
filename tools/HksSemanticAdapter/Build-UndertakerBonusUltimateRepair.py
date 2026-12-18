"""Repair/audit Undertaker's bonus-first ultimate route using existing HKS tools.

Only the two dispatchers and the per-cast refund latch are changed. The audit
executes selected original callbacks with explicit engine mocks; it is not
gameplay or proof of native gauge consumption.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

import SourceFunctionPatch as patch


OWNERS = ("ExecAttack", "ExecAirUlt", "UndertakerBeginUltimate")
OLD_BONUS = "env(GetSpEffectID, 709300) == TRUE and env(IsUltimateArtReady) ~= TRUE"
OLD_GAUGE = "s.ownGauge = not (" + OLD_BONUS + ")"


def digest(raw: bytes) -> str:
    return hashlib.sha256(raw).hexdigest()


def select(text: str, name: str):
    _, declarations = patch.parse(text)
    matches = [d for d in declarations if d["name"] == name]
    # The original ExecAttack is captured by existing wrappers. Select its
    # unique Undertaker route, never the later wrapper with the same name.
    if name == "ExecAttack":
        matches = [d for d in matches if "UndertakerBeginUltimate()" in text[d["start"]:d["end"]]]
    if len(matches) != 1:
        raise ValueError("Missing/ambiguous Undertaker callback: " + name)
    selected = matches[0]
    all_named = [d for d in declarations if d["name"] == name]
    return selected, all_named.index(selected)


def repair(source: Path, output: Path, report: Path):
    raw = source.read_bytes()
    text = raw.decode("utf-8-sig")
    functions = []
    for name in OWNERS:
        declaration, occurrence = select(text, name)
        before = OLD_GAUGE if name == "UndertakerBeginUltimate" else OLD_BONUS
        after = 's.ownGauge = GetVariable("IsBonusUlt") ~= 1' if name == "UndertakerBeginUltimate" else "env(GetSpEffectID, 709300) == TRUE"
        functions.append({
            "name": name,
            "occurrence": occurrence,
            "expectedBodyTokenHash": declaration["bodyTokenHash"],
            "tokenEdits": [{"beforeTokens": [t.value for t in patch.hks.lex_hks(before)],
                            "afterSource": after, "expectedCount": 1}],
        })
    config = report.with_suffix(".patch.json")
    config.parent.mkdir(parents=True, exist_ok=True)
    config.write_text(json.dumps({"input": str(source.resolve()),
                                 "expectedInputSha256": digest(raw),
                                 "functions": functions}, indent=2), encoding="utf-8")
    patch.run(config, output, report)


def restore_retry(source: Path, output: Path, report: Path):
    raw = source.read_bytes()
    text = raw.decode("utf-8-sig")
    original_state = "{refundStage=0, castAge=0, clearPending=false, ownGauge=false}"
    retry_state = "{refundStage=0, castAge=0, clearPending=false, ownGauge=false, retryJumpWindow=0, retryJumpBuffer=0, retryJumpPressed=false, retryJumpPending=false}"
    request_gate = "env(ActionRequest, ACTION_ARM_JUMP) == FALSE and env(IsAIJumpRequested) == FALSE"
    retry_gate = request_gate + ' and not (env(GetHeroID) == HERO_ATTACKER and type(UT_REFUND_FLOW) == "table" and UT_REFUND_FLOW.retryJumpPending == true)'
    begin_reset = "s.clearPending = true"
    retry_reset = "s.clearPending = true\n    s.retryJumpWindow = 0\n    s.retryJumpBuffer = 0\n    s.retryJumpPressed = env(ActionDuration, ACTION_ARM_JUMP) > 0\n    s.retryJumpPending = false"
    definitions = {
        "UndertakerJumpState": (original_state, retry_state),
        "UndertakerBeginUltimate": (begin_reset, retry_reset),
        "ExecJump": (request_gate, retry_gate),
    }
    functions = []
    for name, (before, after) in definitions.items():
        declaration, occurrence = select(text, name)
        functions.append({"name": name, "occurrence": occurrence,
                          "expectedBodyTokenHash": declaration["bodyTokenHash"],
                          "tokenEdits": [{"beforeTokens": [t.value for t in patch.hks.lex_hks(before)],
                                          "afterSource": after, "expectedCount": 1}]})
    declaration, occurrence = select(text, "UndertakerExtrasUpdate")
    if declaration["bodyTokenHash"] != "f62fa0db7d9fcbaeecf17591f7402f03d5c1c58fca49dd54401f7944fed725a2":
        raise ValueError("Miss/refund callback preimage differs; review its existing semantics first")
    functions.append({"name": "UndertakerExtrasUpdate", "occurrence": occurrence,
                      "expectedBodyTokenHash": declaration["bodyTokenHash"],
                      "replacementSource": (Path(__file__).parent / "profiles/undertaker-miss-retry-v1.hks").read_text(encoding="utf-8").strip()})
    config = report.with_suffix(".patch.json")
    config.parent.mkdir(parents=True, exist_ok=True)
    config.write_text(json.dumps({"input": str(source.resolve()),
                                 "expectedInputSha256": digest(raw), "functions": functions}, indent=2), encoding="utf-8")
    patch.run(config, output, report)


def audit(source: Path, report: Path, include_retry: bool = False) -> int:
    from skill_branch_contract import make_runtime
    raw = source.read_bytes()
    text = raw.decode("utf-8-sig")
    names = ["ExecAttack", "ExecAirUlt", "UndertakerBeginUltimate",
             "UndertakerJumpState", "UndertakerExtrasUpdate", "ExecAttackerUltCounterReset"]
    if include_retry:
        names.append("ExecJump")
    fragments, owners = [], []
    for name in names:
        declaration, occurrence = select(text, name)
        fragments.append(text[declaration["start"]:declaration["end"]])
        owners.append({"name": name, "occurrence": occurrence,
                       "bodyTokenHash": declaration["bodyTokenHash"]})
    # Never execute the source main chunk or choose the last duplicate by name.
    view = "\n".join(fragments)
    runtime, _ = make_runtime(view, names)
    harness = Path(__file__).parent / "profiles/undertaker-bonus-ultimate-gauge-v1.lua"
    result = runtime.execute(harness.read_text(encoding="utf-8"))
    retry_harness = Path(__file__).parent / "profiles/undertaker-miss-retry-v1.lua"
    if include_retry:
        result += "\n" + runtime.execute(retry_harness.read_text(encoding="utf-8"))
    cases = []
    for line in result.splitlines():
        identifier, actual, expected = line.split("\t")
        cases.append({"case": identifier, "actual": actual, "expected": expected,
                      "status": "PASS" if actual == expected else "FAIL"})
    if not cases or len({c["case"] for c in cases}) != len(cases):
        raise ValueError("Empty/duplicate audit cases")
    if source.read_bytes() != raw:
        raise ValueError("Source changed during audit")
    failures = [c for c in cases if c["status"] == "FAIL"]
    summary = {"status": "FAIL" if failures else "PASS", "caseCount": len(cases),
               "failureCount": len(failures)}
    report.parent.mkdir(parents=True, exist_ok=True)
    report.write_text(json.dumps({**summary, "source": str(source.resolve()),
                                  "sourceSha256": digest(raw), "selectedFunctions": owners,
                                  "selectedSourceSha256": digest(view.encode("utf-8")),
                                  "harness": str(harness.resolve()),
                                  "harnessSha256": digest(harness.read_bytes()),
                                  "retryHarnessSha256": digest(retry_harness.read_bytes()) if include_retry else None,
                                  "sourceUnchanged": True, "engineApisSimulated": True,
                                  "gameplayVerified": False, "cases": cases}, indent=2), encoding="utf-8")
    print(json.dumps(summary))
    return bool(failures)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("patch", "audit", "retry-patch", "retry-audit"))
    parser.add_argument("--input", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    if args.report.resolve() == args.input.resolve():
        parser.error("Report cannot overwrite source")
    if args.mode in ("patch", "retry-patch"):
        if args.output is None:
            parser.error("patch requires --output")
        (restore_retry if args.mode == "retry-patch" else repair)(args.input, args.output, args.report)
    else:
        raise SystemExit(audit(args.input, args.report, include_retry=args.mode == "retry-audit"))
