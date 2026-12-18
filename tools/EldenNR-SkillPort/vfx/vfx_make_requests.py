"""Stage 7a: Generate ComponentReplay prepare-request.json and package-request.json from <WORK>/vfx/pack/plan.json."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

P = Path(__file__).resolve().parents[3]


def make_requests(vfx_dir: Path):
    plan = json.loads((vfx_dir / "pack/plan.json").read_text(encoding="utf-8-sig"))
    id_req = json.loads((vfx_dir / "pack/id-request.json").read_text(encoding="utf-8-sig"))
    resolved_base_path = vfx_dir / "pack/resolved-base.json"
    assert resolved_base_path.is_file(), f"Run Resolve-EldenNRSourceBase.ps1 first: {resolved_base_path}"
    resolved_base = json.loads(resolved_base_path.read_text(encoding="utf-8-sig"))

    purpose = plan.get("purpose") or f"{plan['componentId']} native SFX/MATBIN port"
    consumers = plan.get("consumers") or ["F6:ManualVfxProbe"]

    changes = []
    ids = []
    for m in plan["members"]:
        f = vfx_dir / "payload" / m["leaf"]
        assert f.is_file(), f"Missing payload file: {f}"
        sha = hashlib.sha256(f.read_bytes()).hexdigest()
        changes.append({
            "state": "retained",
            "operationId": m["leaf"],
            "operation": "ADD",
            "location": {
                "physicalPath": m["bank"],
                "logicalOwner": "BINDER_MEMBER",
                "unit": m["leaf"],
                "ownerKey": f"BINDER_MEMBER:{m['bank']}:{m['leaf']}",
            },
            "purpose": purpose,
            "dependencies": [],
            "implementation": {
                "tool": "ComponentReplay",
                "source": resolved_base["packageId"],
                "method": "private typed native SFX and MATBIN member additions",
                "verification": "packed readback + winding + RichModel contract",
            },
            "batch": {
                "kind": "BINDER_MEMBER",
                "physicalPath": m["bank"],
                "spec": {
                    "memberId": m["memberId"],
                    "memberName": m["name"],
                    "memberFlags": 2,
                    "requireExactId": True,
                    "beforeSha256": None,
                    "acceptedSha256": sha,
                    "payload": str(f),
                },
            },
        })
        if m.get("type"):
            ids.append({
                "type": m["type"],
                "id": m["runtimeId"],
                "physicalPath": m["bank"],
                "definitionOwner": f"FXR:{m['runtimeId']}" if m["type"] == "FXR" else f"MEMBER:{m['bank']}:{m['name']}",
                "semanticName": m["leaf"],
                "consumers": consumers,
                "remappable": False,
            })

    prepare_req = {
        "schemaVersion": 1,
        "componentId": plan["componentId"],
        "taskId": plan["taskId"],
        "sourceAuthority": {"sourceBase": resolved_base},
        "purpose": purpose,
        "assetsRoot": str(vfx_dir),
        "buildTarget": "integrated-only",
        "dependencies": [],
        "providers": {"exports": [], "imports": []},
        "changes": changes,
        "ids": {"ids": ids},
        "reservationRequest": {"requests": id_req["requests"]},
        "acceptance": {"gameplayAccepted": False},
    }
    (vfx_dir / "pack/prepare-request.json").write_text(json.dumps(prepare_req, ensure_ascii=False, indent=2), encoding="utf-8")

    pkg_root = vfx_dir / "output" / plan["packageId"]
    package_req = {
        "package": {
            "packageRoot": str(pkg_root),
            "packageId": plan["packageId"],
            "purpose": f"{purpose} (TEST_ONLY)",
            "isolatedSaveExtension": plan["isolatedSaveExtension"],
        }
    }
    (vfx_dir / "pack/package-request.json").write_text(json.dumps(package_req, ensure_ascii=False, indent=2), encoding="utf-8")
    print(f"PREPARE_REQUEST_OK: {len(changes)} changes, {len(ids)} runtime IDs -> {pkg_root}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--work", type=Path, required=True, help="VFX directory (<WORK>/vfx)")
    args = ap.parse_args()
    make_requests(args.work.resolve())


if __name__ == "__main__":
    main()
