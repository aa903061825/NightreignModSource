"""Unified CLI entry point for SkillPort VFX pipeline.

Usage:
  py -3.11 vfxport.py <WORK> <stages...> [options]

Stages:
  inventory   - Stage 1: Inspect Relink EST layers, geometries, textures, child calls
  ref         - Stage 2: Export trimmed Relink source packs & synced motion pairs for preview
  convert     - Stage 3a (Universal): Auto-convert Relink EST -> 1:1 NR spec.json + raw textures/atlases + plan.json
  spec        - Stage 3a: Run universal converter (if vfx.json has 'converter') or <WORK>/vfx/build_spec.py
  textures    - Stage 3b: Encode PNG textures -> BC7_UNORM DDS with full mip chains
  assets      - Stage 3c: Build FLVER + MATBIN + TPF payloads from spec.json + plan.json
  fxr         - Stage 3d: Compile declarative FXR node trees + ffxreslist payloads + contract checks
  preview     - Stage 4: Write preview_config.json and bundle standalone HTML preview
  gates - Stage 5: Run gates (bg <=0.03, per-unit IoU/RGB/dBg, composite fx%)
  sfx         - Stage 6: Write <WORK>/vfx/sfx.json from vfx.json taeSchedule (ready for skillport.py tae bnd)
  verify      - Stage 7b: Full packed-readback verification (unpack, winding, BC7 decode, readback, PSNR, PortKit, TAE, standalone, strict gates)
  all         - Run full pipeline: inventory -> ref -> spec -> textures -> assets -> fxr -> preview -> gates -> sfx
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
from pathlib import Path

TOOL_DIR = Path(__file__).resolve().parent
import sys
PY311 = sys.executable


def _env() -> dict[str, str]:
    e = os.environ.copy()
    return e


def run(cmd: list[str], cwd: Path | None = None):
    print("+", " ".join(str(c) for c in cmd), flush=True)
    subprocess.run([str(c) for c in cmd], cwd=str(cwd) if cwd else None, env=_env(), check=True)


def write_preview_config(vfx_dir: Path):
    cfg = json.loads((vfx_dir / "vfx.json").read_text(encoding="utf-8-sig"))
    pcfg = {
        "title": cfg.get("title", "技能特效预览"),
        "subtitle": cfg.get("subtitle", ""),
        "character": cfg.get("character", "pl1400"),
        "weapon": cfg.get("weapon", "wp1400"),
        "moves": [],
    }
    if cfg.get("rightEnv"):
        pcfg["rightEnv"] = cfg["rightEnv"]
    for mv in cfg.get("moves", []):
        pcfg["moves"].append({
            "id": mv["id"],
            "label": mv.get("label", mv["id"]),
            "leftLabel": mv.get("leftLabel"),
            "rightLabel": mv.get("rightLabel"),
            "character": mv.get("character", cfg.get("character", "pl1400")),
            "weapon": mv.get("weapon", cfg.get("weapon", "wp1400")),
            "duration": mv.get("duration"),
            "defaultTime": mv.get("defaultTime", 0.5),
            "refFrame": mv.get("refFrame"),
            "dummyZ": mv.get("dummyZ", 2.65),
            "wallZ": mv.get("wallZ", 14.0),
            "phases": mv.get("phases", []),
            "views": mv.get("views", {}),
            "layerFilters": mv.get("layerFilters", []),
            "axesMarkers": mv.get("axesMarkers", {}),
            "taeSchedule": mv.get("taeSchedule", []),
        })
    out = vfx_dir / "preview/preview_config.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(pcfg, ensure_ascii=False, indent=2), encoding="utf-8")
    print(f"PREVIEW_CONFIG_OK: {out} ({len(pcfg['moves'])} moves)")


def write_sfx_json(vfx_dir: Path):
    cfg = json.loads((vfx_dir / "vfx.json").read_text(encoding="utf-8-sig"))
    sfx_out: dict[str, list[dict]] = {}
    for mv in cfg.get("moves", []):
        evs = []
        for ev in mv.get("taeSchedule", []):
            item = {
                "start": round(float(ev["start"]), 5),
                "end": round(float(ev["end"]), 5),
                "ffx": int(ev.get("ffx", ev.get("fxrId"))),
                "dmy": int(ev.get("dmy", ev.get("dummy", 900))),
            }
            if "follow" in ev:
                item["follow"] = bool(ev["follow"])
            if "ignoreDmyAngle" in ev:
                item["ignoreDmyAngle"] = bool(ev["ignoreDmyAngle"])
            evs.append(item)
        sfx_out[mv["id"]] = evs
    out = vfx_dir / "sfx.json"
    out.write_text(json.dumps(sfx_out, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"SFX_JSON_OK: {out} ({ {k: len(v) for k, v in sfx_out.items()} })")


def main():
    ap = argparse.ArgumentParser(description="SkillPort VFX unified pipeline CLI.")
    ap.add_argument("work", type=Path, help="Task workspace root (<WORK>, containing vfx/vfx.json)")
    ap.add_argument("stages", nargs="+", help="One or more stages: inventory ref spec textures assets fxr preview gates sfx verify all")
    ap.add_argument("--move", default=None, help="Filter to a single move id for ref/gates")
    ap.add_argument("--plan", default="v1", help="Plan for preview/gates (v1 | readback)")
    ap.add_argument("--mode", default="realgame", help="Render mode for gates (realgame | realgame_dark | legacy)")
    ap.add_argument("--out", default="r8-gates", help="Subdir under vfx/analysis for gates")
    ap.add_argument("--axes", action="store_true", help="Also capture coordinate axes alignment sheet in gates")
    ap.add_argument("--strict", action="store_true", help="Exit non-zero if any gate fails")
    ap.add_argument("--compose-only", action="store_true", help="Re-compose gate sheets from existing raw screenshots")
    ap.add_argument("--skip-strict-gates", action="store_true", help="Skip strict gates during verify")
    args = ap.parse_args()

    work = args.work.resolve()
    vfx_dir = work / "vfx"
    stages = args.stages
    if "all" in stages:
        stages = ["inventory", "ref", "spec", "textures", "assets", "fxr", "preview", "gates", "sfx"]

    for st in stages:
        print(f"\n=== [vfxport] stage={st} work={work} ===", flush=True)
        if st == "inventory":
            run([PY311, str(TOOL_DIR / "vfx_inventory.py"), "--work", str(work)])
        elif st == "ref":
            cmd = [PY311, str(TOOL_DIR / "vfx_export_preview.py"), "--work", str(work)]
            if args.move:
                cmd += ["--move", args.move]
            run(cmd)
            write_preview_config(vfx_dir)
        elif st == "convert":
            run([PY311, str(TOOL_DIR / "vfx_convert_relink.py"), "--work", str(work)])
            write_preview_config(vfx_dir)
        elif st == "spec":
            cfg = json.loads((vfx_dir / "vfx.json").read_text(encoding="utf-8-sig"))
            if cfg.get("converter"):
                run([PY311, str(TOOL_DIR / "vfx_convert_relink.py"), "--work", str(work)])
            else:
                spec_script = vfx_dir / "build_spec.py"
                assert spec_script.is_file(), f"Missing workspace spec builder: {spec_script}"
                run([PY311, str(spec_script)], cwd=work)
            write_preview_config(vfx_dir)
        elif st == "textures":
            run([PY311, str(TOOL_DIR / "vfx_build_textures.py"), "--work", str(vfx_dir)])
        elif st == "assets":
            run(["pwsh", "-NoProfile", "-File", str(TOOL_DIR / "vfx_build_assets.ps1"), "-Work", str(vfx_dir), "-TemplatesDir", str(TOOL_DIR / "templates")])
        elif st == "fxr":
            run(["node", str(TOOL_DIR / "vfx_build_fxr.mjs"), "--work", str(vfx_dir), "--templates", str(TOOL_DIR / "templates")])
        elif st == "preview":
            write_preview_config(vfx_dir)
            run(["node", str(TOOL_DIR / "vfx_make_standalone.mjs"), "--work", str(vfx_dir), f"--plan={args.plan}"])
        elif st == "gates":
            write_preview_config(vfx_dir)
            cmd = ["node", str(TOOL_DIR / "vfx_gates.mjs"), "--work", str(vfx_dir), f"--plan={args.plan}", f"--mode={args.mode}", f"--out={args.out}"]
            if args.move:
                cmd += [f"--move={args.move}"]
            if args.axes:
                cmd += ["--axes"]
            if args.strict:
                cmd += ["--strict"]
            if args.compose_only:
                cmd += ["--compose-only"]
            run(cmd)
        elif st == "sfx":
            write_sfx_json(vfx_dir)
        elif st == "verify":
            cmd = ["pwsh", "-NoProfile", "-File", str(TOOL_DIR / "vfx_verify.ps1"), "-Work", str(work)]
            if args.skip_strict_gates:
                cmd += ["-SkipStrictGates"]
            run(cmd)
        else:
            raise SystemExit(f"Unknown stage: {st}")


if __name__ == "__main__":
    main()
