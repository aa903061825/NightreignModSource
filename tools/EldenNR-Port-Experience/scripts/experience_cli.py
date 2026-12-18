"""Rank user-supplied JSON cases by field and text matches."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import sys
import uuid
from datetime import datetime, timezone
from pathlib import Path
from typing import Any


EXPERIENCE_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_REGISTRY = EXPERIENCE_ROOT / "experience" / "cases"
CASE_ID_RE = re.compile(r"^[a-z0-9][a-z0-9._-]{2,127}$")
MATCH_FIELDS = (
    "sourceModes",
    "routeFamilies",
    "objectFamilies",
    "symptoms",
    "owners",
    "tags",
)
QUERY_WEIGHTS = {
    "sourceModes": 4,
    "routeFamilies": 7,
    "objectFamilies": 3,
    "symptoms": 10,
    "owners": 6,
    "tags": 2,
}

class ExperienceError(ValueError):
    pass


def emit(payload: dict[str, Any], exit_code: int = 0) -> int:
    print(json.dumps(payload, ensure_ascii=False, separators=(",", ":")))
    return exit_code


def read_json(path: Path) -> dict[str, Any]:
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError as exc:
        raise ExperienceError(f"FILE_NOT_FOUND:{path}") from exc
    except json.JSONDecodeError as exc:
        raise ExperienceError(f"INVALID_JSON:{path}:{exc.lineno}:{exc.colno}") from exc
    if not isinstance(value, dict):
        raise ExperienceError(f"JSON_ROOT_NOT_OBJECT:{path}")
    # Older accepted records and Work attempts keep their original bytes.
    # Normalize the historical field at the read boundary, without widening tags.
    match = value.get("match")
    if isinstance(match, dict) and "weaponFamilies" in match:
        if "objectFamilies" in match and match["objectFamilies"] != match["weaponFamilies"]:
            raise ExperienceError(f"MATCH_FAMILY_ALIAS_CONFLICT:{path}")
        match["objectFamilies"] = match.pop("weaponFamilies")
    return value


def strings(values: list[str] | None) -> list[str]:
    result: list[str] = []
    for raw in values or []:
        for item in raw.split(","):
            item = item.strip()
            if item and item not in result:
                result.append(item)
    return result


def nonempty(value: Any) -> bool:
    return isinstance(value, str) and bool(value.strip())


def list_of_strings(value: Any) -> bool:
    return isinstance(value, list) and all(nonempty(item) for item in value)


def canonical(value: str) -> str:
    value = value.casefold().strip()
    value = re.sub(r"[\s\\/\-:]+", "_", value)
    return re.sub(r"_+", "_", value)


def nested(value: dict[str, Any], *keys: str) -> Any:
    current: Any = value
    for key in keys:
        if not isinstance(current, dict):
            return None
        current = current.get(key)
    return current


def is_merged_case(case: dict[str, Any]) -> bool:
    merge = case.get("merge")
    return isinstance(merge, dict) and merge.get("status") == "MERGED"


def load_cases(registry: Path) -> tuple[list[tuple[Path, dict[str, Any]]], list[dict[str, Any]]]:
    cases: list[tuple[Path, dict[str, Any]]] = []
    failures: list[dict[str, Any]] = []
    if not registry.is_dir():
        return cases, failures
    for path in sorted(registry.glob("*.json")):
        try:
            case = read_json(path)
        except ExperienceError as exc:
            failures.append({"path": str(path), "issues": [str(exc)]})
            continue
        issues = []
        if not isinstance(case.get('match'), dict) or not isinstance(case.get('caseId'), str):
            issues.append('Expected caseId and match')
        elif any(not list_of_strings(v) for v in case['match'].values() if v):
            issues.append('Expected lists of strings in match')
        decision = case.get('decision')
        if not isinstance(decision, dict) or not all(k in decision for k in ('summary','useWhen','avoid','boundaries')):
            issues.append('Incomplete decision')
        if not all(k in case for k in ('kind','confidence','reusePolicy')) or not isinstance(case.get('evidence'), list):
            issues.append('Missing metadata')
        if issues:
            failures.append({"path": str(path), "issues": issues})
        else:
            cases.append((path, case))
    return cases, failures


TEXT_ALIASES = {
    "私有事件没有动作": "private_event_no_action",
    "新增私有施法事件后按键无动作": "private_event_no_action",
}


def text_terms(text: str) -> list[str]:
    return list(dict.fromkeys(t.strip() for t in re.split(r"[,，;；、\n\r]+", text) if t.strip()))


def match_case(case: dict[str, Any], query: dict[str, list[str]], text: str) -> tuple[int, list[dict[str, Any]]]:
    score = 0
    reasons = []
    match = case["match"]
    for field_name, requested in query.items():
        if not requested:
            continue
        available = [canonical(item) for item in match.get(field_name, [])]
        field_score = 0
        matched_terms = []
        for item in requested:
            key = canonical(item)
            if key in available:
                field_score += QUERY_WEIGHTS[field_name]
                matched_terms.append(item)
            elif field_name != "objectFamilies" and any(
                key in candidate or candidate in key for candidate in available
            ):
                field_score += max(1, QUERY_WEIGHTS[field_name] // 2)
                matched_terms.append(item)
        if field_score == 0:
            return 0, []
        score += field_score
        reasons.append({"field": "match." + field_name, "terms": matched_terms, "score": field_score})
    if text:
        fields = [("match." + key, case["match"].get(key, []), 8) for key in MATCH_FIELDS]
        fields += [("decision." + key, value, 4) for key, value in case.get("decision", {}).items()]
        fields += [(key, case.get(key, ""), 3) for key in ("caseId", "hypothesis", "intervention", "prediction")]
        fields += [(key, value, 1) for key, value in case.items() if key not in {"match", "decision", "caseId", "hypothesis", "intervention", "prediction"}]
        for token in text_terms(text):
            variants = [(token, False)]
            if token in TEXT_ALIASES:
                variants.append((TEXT_ALIASES[token], True))
            hits = []
            for term, alias in variants:
                for field, value, weight in fields:
                    # Aliases match only the declared symptom, never incidental prose.
                    if alias and field != "match.symptoms":
                        continue
                    if canonical(term) in canonical(json.dumps(value, ensure_ascii=False)):
                        hits.append({"field": field, "term": token, "matchedTerm": term, "viaAlias": alias, "score": weight})
            if hits:
                # Repeated mentions do not inflate relevance; keep all locations explainable.
                score += max(hit["score"] for hit in hits)
                reasons.extend(hits)
    return score, reasons


def score_case(case: dict[str, Any], query: dict[str, list[str]], text: str) -> int:
    return match_case(case, query, text)[0]


def cmd_query(args: argparse.Namespace) -> int:
    cases, invalid = load_cases(args.registry)
    query = {
        "sourceModes": strings(args.source_mode),
        "routeFamilies": strings(args.route_family),
        "objectFamilies": strings(args.object_family),
        "symptoms": strings(args.symptom),
        "owners": strings(args.owner),
        "tags": strings(args.tag),
    }
    if not any(query.values()) and not text_terms(args.text or ""):
        return emit({"status": "FAIL", "code": "QUERY_REQUIRES_AT_LEAST_ONE_KEY"}, 2)
    ranked: list[tuple[int, dict[str, Any], list[dict[str, Any]]]] = []
    for _, case in cases:
        if not args.include_merged and is_merged_case(case):
            continue
        score, reasons = match_case(case, query, args.text or "")
        if score > 0:
            ranked.append((score, case, reasons))
    ranked.sort(key=lambda item: (-item[0], item[1]["caseId"]))
    matches = []
    for score, case, reasons in ranked[: args.limit]:
        provider = case.get("provider") or {}
        matches.append(
            {
                "score": score,
                "matchedFields": reasons,
                "match": case["match"],
                "caseId": case["caseId"],
                "kind": case["kind"],
                "confidence": case["confidence"],
                "summary": case["decision"]["summary"],
                "useWhen": case["decision"]["useWhen"],
                "avoid": case["decision"]["avoid"],
                "boundaries": case["decision"]["boundaries"],
                "providerComponent": provider.get("componentJson"),
                "providerOwnerIds": provider.get("ownerIds", []),
                "evidence": case["evidence"][:2],
                "reusePolicy": case["reusePolicy"],
                "mergedFrom": case.get("mergedFrom", []),
                "mergedInto": nested(case, "merge", "into"),
            }
        )
    return emit(
        {
            "status": "PASS",
            "schema": "EldenNR.PortExperienceQuery.v1",
            "registryStatus": "PARTIAL" if invalid else "VALID",
            "validCaseCount": len(cases),
            "canonicalCaseCount": sum(1 for _, case in cases if not is_merged_case(case)),
            "mergedCasesExcluded": 0
            if args.include_merged
            else sum(1 for _, case in cases if is_merged_case(case)),
            "invalidCases": invalid,
            "query": {key: value for key, value in query.items() if value},
            "text": args.text or None,
            "matchCount": len(matches),
            "totalMatchCount": len(ranked),
            "truncated": len(ranked) > len(matches),
            "normalizedTextTerms": text_terms(args.text or ""),
            "nextQueryHint": None if ranked else "零命中不代表无经验；改用实际对象别名、字段或函数分别查询。",
            "matches": matches,
        }
    )

def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--registry", type=Path, default=DEFAULT_REGISTRY)
    subparsers = parser.add_subparsers(dest="command", required=True)

    query = subparsers.add_parser("query")
    query.add_argument("--source-mode", action="append")
    query.add_argument("--route-family", action="append")
    query.add_argument("--object-family", "--weapon-family", dest="object_family", action="append")
    query.add_argument("--symptom", action="append")
    query.add_argument("--owner", action="append")
    query.add_argument("--tag", action="append")
    query.add_argument("--text")
    query.add_argument("--limit", type=int, default=4, choices=range(1, 21))
    query.add_argument("--include-merged", action="store_true")
    query.set_defaults(func=cmd_query)
    return parser


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()
    args.registry = args.registry.resolve()
    try:
        return args.func(args)
    except ExperienceError as exc:
        return emit({"status": "FAIL", "code": str(exc)}, 2)


if __name__ == "__main__":
    sys.exit(main())
