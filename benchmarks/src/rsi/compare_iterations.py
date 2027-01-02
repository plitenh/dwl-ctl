#!/usr/bin/env python3
"""Compare two dwl-ctl recognition evaluation reports for RSI regressions."""

from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path
from typing import Any


COMPONENTS = (
    "text_accuracy",
    "element_f1",
    "serialization_accuracy",
    "decision_accuracy",
    "score",
)


def read_report(path: Path) -> dict[str, Any]:
    report = json.loads(path.read_text(encoding="utf-8"))
    cases = report.get("cases")
    if not isinstance(cases, list) or not cases:
        raise ValueError(f"{path}: report must contain a non-empty cases array")
    if not isinstance(report.get("score"), (int, float)):
        raise ValueError(f"{path}: report is missing numeric overall score")
    seen: set[str] = set()
    for case in cases:
        if not isinstance(case, dict) or not isinstance(case.get("id"), str):
            raise ValueError(f"{path}: every case must have an id")
        if case["id"] in seen:
            raise ValueError(f"{path}: duplicate case id {case['id']!r}")
        seen.add(case["id"])
        for component in COMPONENTS:
            value = case.get(component)
            if not isinstance(value, (int, float)) or not math.isfinite(value):
                raise ValueError(f"{path}: {case['id']} is missing numeric {component}")
    return report


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--min-improvement", type=float, default=0.01)
    parser.add_argument("--max-regression", type=float, default=0.0)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    if (
        not math.isfinite(args.min_improvement)
        or args.min_improvement < 0
        or not math.isfinite(args.max_regression)
        or args.max_regression < 0
    ):
        parser.error("improvement and regression tolerances must be finite and non-negative")

    try:
        baseline = read_report(args.baseline)
        candidate = read_report(args.candidate)
    except (OSError, json.JSONDecodeError, ValueError) as error:
        print(f"invalid evaluation report: {error}", file=sys.stderr)
        return 2

    baseline_cases = {case["id"]: case for case in baseline["cases"]}
    candidate_cases = {case["id"]: case for case in candidate["cases"]}
    if baseline_cases.keys() != candidate_cases.keys():
        print("baseline and candidate must contain the same case IDs", file=sys.stderr)
        return 2
    for field in ("ocr_model", "decision_model"):
        if baseline.get(field) != candidate.get(field):
            print(f"baseline and candidate must use the same {field}", file=sys.stderr)
            return 2

    deltas: dict[str, float] = {
        "overall_score": float(candidate["score"]) - float(baseline["score"])
    }
    regressions: list[dict[str, Any]] = []
    for component in COMPONENTS:
        base_value = float(baseline["score"]) if component == "score" else None
        candidate_value = float(candidate["score"]) if component == "score" else None
        if component != "score":
            # Aggregate component scores are the mean over the identical case set.
            base_value = sum(float(case[component]) for case in baseline_cases.values()) / len(
                baseline_cases
            )
            candidate_value = sum(
                float(case[component]) for case in candidate_cases.values()
            ) / len(candidate_cases)
        delta = candidate_value - base_value
        deltas[component] = delta
        if delta < -args.max_regression:
            regressions.append(
                {
                    "scope": "aggregate",
                    "metric": component,
                    "delta": round(delta, 6),
                }
            )
    for case_id in sorted(baseline_cases):
        for component in COMPONENTS:
            delta = float(candidate_cases[case_id][component]) - float(
                baseline_cases[case_id][component]
            )
            if delta < -args.max_regression:
                regressions.append(
                    {
                        "scope": case_id,
                        "metric": component,
                        "delta": round(delta, 6),
                    }
                )

    improved = deltas["overall_score"] >= args.min_improvement
    report = {
        "schema_version": 1,
        "baseline": str(args.baseline),
        "candidate": str(args.candidate),
        "minimum_improvement": args.min_improvement,
        "maximum_regression": args.max_regression,
        "deltas": {key: round(value, 6) for key, value in deltas.items()},
        "regressions": regressions,
        "improved": improved and not regressions,
    }
    text = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.report:
        try:
            args.report.parent.mkdir(parents=True, exist_ok=True)
            args.report.write_text(text, encoding="utf-8")
        except OSError as error:
            print(f"could not write comparison report: {error}", file=sys.stderr)
            return 1
    print(text, end="")
    return 0 if report["improved"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
