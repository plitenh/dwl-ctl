#!/usr/bin/env python3
"""Aggregate benchmark JSONL outputs into one summary JSON."""

from __future__ import annotations

import argparse
import json
import pathlib
import sys

METRIC_KEYS = [
    "dataset_name",
    "max_concurrency",
    "completed",
    "request_throughput",
    "output_throughput",
    "total_throughput",
    "mean_ttft_ms",
    "p95_ttft_ms",
    "mean_tpot_ms",
    "p95_tpot_ms",
    "mean_e2e_latency_ms",
]


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--output-dir",
        type=pathlib.Path,
        default=pathlib.Path(__file__).resolve().parents[2] / "artifacts" / "benchmarks",
    )
    args = parser.parse_args(argv)

    if not args.output_dir.is_dir():
        print(f"no benchmark output dir: {args.output_dir}")
        return 1

    summary = {"runs": []}
    for case_dir in sorted(args.output_dir.iterdir()):
        if not case_dir.is_dir():
            continue
        for result_file in sorted(case_dir.glob("*.jsonl")):
            records = []
            with result_file.open(encoding="utf-8") as stream:
                for line in stream:
                    if line.strip():
                        records.append(json.loads(line))
            if not records:
                continue
            result = records[-1]
            row = {
                "case": case_dir.name,
                "run": result_file.name,
                **{key: result.get(key) for key in METRIC_KEYS},
                "cache_report": result.get("cache_report"),
            }
            summary["runs"].append(row)

    summary_path = args.output_dir / "summary.json"
    summary_path.write_text(
        json.dumps(summary, indent=2, sort_keys=True) + "\n", encoding="utf-8"
    )
    print(f"wrote {summary_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
