"""Fail-closed guards using a caller's actual successful local-bank repair."""
import argparse
import copy
import hashlib
import importlib.util
import json
from pathlib import Path

TOOL = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("local_play_bank", TOOL / "Repair-WwiseLocalPlayBank.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--source-config", required=True)
p.add_argument("--positive-report", required=True)
p.add_argument("--work", required=True)
args = p.parse_args()
original = module.read(args.source_config)
positive = module.read(args.positive_report)
if (positive["status"] != "PASS" or positive["inputSha256"] != original["inputSha256"]
        or positive["actions"] != original["actions"]
        or module.digest(Path(positive["output"]).read_bytes()) != positive["outputSha256"]):
    raise ValueError("Positive receipt does not match this fixture")
work = Path(args.work).resolve()
work.mkdir(parents=True, exist_ok=False)
cases = []

def test(name, change, message, occupied=False):
    root = work / name
    root.mkdir()
    c = copy.deepcopy(original)
    c["work"] = str(root / "codec")
    change(c)
    config, output, report = root / "config.json", root / "output.bnk", root / "report.json"
    module.save(config, c)
    if occupied:
        output.write_bytes(b"PROTECTED_EXISTING_OUTPUT")
    try:
        module.repair(config, output, report)
    except ValueError as exc:
        if message not in str(exc):
            raise
        if report.exists() or (not occupied and output.exists()):
            raise AssertionError("Rejected mutation wrote a bank or success receipt")
        if occupied and output.read_bytes() != b"PROTECTED_EXISTING_OUTPUT":
            raise AssertionError("Existing output changed")
        cases.append({"name": name, "status": "PASS", "rejection": str(exc), "outputPreserved": True})
    else:
        raise AssertionError("Invalid request was accepted")

test("stale-input", lambda c: c.update(inputSha256="0" * 64), "Input SHA256 changed")
test("wrong-target", lambda c: c["actions"][0].update(expectedTargetId=0), "Playback target preimage differs")
test("wrong-bank-preimage", lambda c: c["actions"][0].update(expectedBankId=1), "Play bank preimage differs")
test("repeated-selector", lambda c: c["actions"].append(copy.deepcopy(c["actions"][0])), "Repeated Action selector")
test("unknown-field", lambda c: c.update(unapproved=True), "Unknown or missing configuration field")
test("existing-output", lambda c: None, "must be new", occupied=True)
if module.digest(Path(original["input"]).read_bytes()) != original["inputSha256"]:
    raise AssertionError("Protected input changed")
module.save(work / "verification.json", {"status": "PASS", "positiveReceipt": str(Path(args.positive_report).resolve()),
    "toolSha256": module.digest((TOOL / "Repair-WwiseLocalPlayBank.py").read_bytes()),
    "correctedActions": positive["correctedActionCount"], "negativeCases": cases,
    "sourceUnchanged": True, "gameplayVerified": False})
print(f"LOCAL_PLAY_BANK_GUARDS_PASS positive={positive['correctedActionCount']} actions; rejected={len(cases)} unsafe requests")
