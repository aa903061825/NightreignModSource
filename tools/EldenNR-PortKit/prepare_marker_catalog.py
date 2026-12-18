"""Build a local marker catalog from a complete InspectParamRows JSON report."""
import argparse
import json
from pathlib import Path
import speffect_markers as markers


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report", type=Path)
    args = parser.parse_args()
    template = markers.load(markers.TOOL / "data" / "speffect-markers.json")
    source = markers.load(args.report)
    provenance = template["reference"]["provenance"]
    if (source.get("schema") != "EldenNR.ParamRowInspection.v1" or
            source.get("param") != "SpEffectParam" or source.get("game") != "nr" or
            source.get("regulationSha256", "").lower() != provenance["regulationSha256"].lower()):
        parser.error("Expected an NR SpEffectParam export matching reference.provenance")
    rows = [r for r in source["rows"] if r["id"] == provenance["rowId"]]
    if len(rows) != 1:
        parser.error("The exact reference row must occur once")
    template["reference"]["cells"] = rows[0]["cells"]
    markers.validate_catalog(template)
    with markers.CATALOG.open("x", encoding="utf-8") as output:
        json.dump(template, output, ensure_ascii=False, indent=2)
    print(markers.CATALOG)


if __name__ == "__main__":
    main()
