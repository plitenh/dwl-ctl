#!/usr/bin/env python3
"""Run CPU-simulated dwl-ctl validation cases in parallel.

This is the project's pre-GPU verification gate. It is intentionally
deterministic: one seed, sorted cases, fixed scoring weights, and a JSONL ledger
so CI can diff pass/fail behaviour between revisions.
"""

from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import pathlib
import sys
import time
import traceback
from concurrent.futures import ThreadPoolExecutor, as_completed
from typing import Any

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

from cases import CASES  # noqa: E402


def run_one(case: Any, seed: int) -> dict[str, Any]:
    started = time.monotonic()
    try:
        metrics = case.fn(seed, ROOT)
        if not isinstance(metrics, dict):
            raise AssertionError(f"case returned non-dict metrics: {type(metrics)!r}")
        result = {
            "case": case.id,
            "layer": case.layer,
            "weight": case.weight,
            "status": "pass",
            "metrics": metrics,
            "duration_s": round(time.monotonic() - started, 6),
        }
    except Exception as exc:  # noqa: BLE001 - validation gate must not crash on one case
        result = {
            "case": case.id,
            "layer": case.layer,
            "weight": case.weight,
            "status": "fail",
            "error": f"{type(exc).__name__}: {exc}",
            "traceback": traceback.format_exc(),
            "duration_s": round(time.monotonic() - started, 6),
        }
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--jobs", type=int, default=2)
    parser.add_argument("--seed", type=int, default=20261225)
    parser.add_argument(
        "--output-dir",
        type=pathlib.Path,
        default=ROOT / "artifacts" / "validation",
    )
    parser.add_argument("--min-score", type=float, default=1.0)
    args = parser.parse_args(argv)

    if args.jobs < 1:
        parser.error("--jobs must be >= 1")
    if not 0.0 <= args.min_score <= 1.0:
        parser.error("--min-score must be in [0, 1]")

    output_dir = args.output_dir.resolve()
    output_dir.mkdir(parents=True, exist_ok=True)

    ordered = sorted(CASES, key=lambda case: (case.layer, case.id))
    results: list[dict[str, Any]] = []
    with ThreadPoolExecutor(max_workers=args.jobs) as executor:
        futures = {
            executor.submit(run_one, case, args.seed): case for case in ordered
        }
        for future in as_completed(futures):
            results.append(future.result())

    results.sort(key=lambda row: (row["layer"], row["case"]))
    total_weight = sum(case.weight for case in ordered)
    passed_weight = sum(row["weight"] for row in results if row["status"] == "pass")
    score = passed_weight / total_weight if total_weight else 0.0
    run_id = hashlib.sha256(
        json.dumps(
            {"seed": args.seed, "results": results},
            sort_keys=True,
            ensure_ascii=False,
        ).encode("utf-8")
    ).hexdigest()[:16]

    summary = {
        "run_id": run_id,
        "seed": args.seed,
        "jobs": args.jobs,
        "score": round(score, 6),
        "passed": sum(row["status"] == "pass" for row in results),
        "failed": sum(row["status"] == "fail" for row in results),
        "total_weight": total_weight,
        "passed_weight": passed_weight,
        "results": results,
    }
    timestamp = dt.datetime.now(dt.timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    ledger_path = output_dir / f"validation-{timestamp}.jsonl"
    with ledger_path.open("w", encoding="utf-8") as stream:
        stream.write(json.dumps(summary, sort_keys=True) + "\n")
    summary_path = output_dir / "summary.json"
    summary_path.write_text(
        json.dumps(summary, indent=2, sort_keys=True) + "\n", encoding="utf-8"
    )

    for row in results:
        status = row["status"].upper()
        detail = row.get("error", row.get("metrics", ""))
        print(f"{status:4} {row['case']} {detail}")

    print(f"score={summary['score']:.3f} run_id={summary['run_id']} ledger={ledger_path}")
    return 0 if summary["score"] >= args.min_score else 1


if __name__ == "__main__":
    sys.exit(main())
