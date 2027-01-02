#!/usr/bin/env python3
"""Measure local dwl-pixel-form latency on the checked-in PNG fixtures."""

from __future__ import annotations

import argparse
import json
import math
import platform
import statistics
import subprocess
import sys
import tempfile
import time
from datetime import datetime, timezone
from pathlib import Path
from typing import Any


ROOT = Path(__file__).resolve().parents[3]
DEFAULT_FIXTURES = ROOT / "ci" / "recognition" / "cases"
DEFAULT_BINARY = ROOT / "result" / "bin" / "dwl-pixel-form"
DEFAULT_REPORT = ROOT / "artifacts" / "benchmarks" / "pixel-form.json"


def percentile(samples: list[float], percentile_value: float) -> float:
    ordered = sorted(samples)
    index = max(0, math.ceil(percentile_value * len(ordered)) - 1)
    return ordered[index]


def resolve_path(path: Path) -> Path:
    return path if path.is_absolute() else (Path.cwd() / path).resolve()


def run_one(binary: Path, image: Path, output: Path) -> float:
    started = time.perf_counter_ns()
    result = subprocess.run(
        [str(binary), "--input", str(image), "--output", str(output)],
        check=False,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        text=True,
    )
    elapsed_ms = (time.perf_counter_ns() - started) / 1_000_000
    if result.returncode != 0:
        raise RuntimeError(
            f"{image.name}: dwl-pixel-form exited {result.returncode}: "
            f"{result.stderr.strip()}"
        )
    try:
        json.loads(output.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise RuntimeError(f"{image.name}: invalid pixel-form JSON: {error}") from error
    return elapsed_ms


def summarize(samples: list[float], image_size: int) -> dict[str, Any]:
    median_ms = statistics.median(samples)
    return {
        "runs": len(samples),
        "latency_ms": {
            "min": round(min(samples), 3),
            "p50": round(median_ms, 3),
            "p95": round(percentile(samples, 0.95), 3),
            "max": round(max(samples), 3),
        },
        "images_per_second": round(1000 / median_ms, 3) if median_ms else None,
        "input_bytes_per_second": (
            round(image_size * 1000 / median_ms, 3) if median_ms else None
        ),
        "samples_ms": [round(sample, 3) for sample in samples],
    }


def source_revision() -> dict[str, Any]:
    try:
        revision = subprocess.run(
            ["git", "-C", str(ROOT), "rev-parse", "HEAD"],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip()
        dirty = subprocess.run(
            ["git", "-C", str(ROOT), "diff", "--quiet", "--", "src"],
            check=False,
        ).returncode != 0
        return {"commit": revision, "src_dirty": dirty}
    except (OSError, subprocess.CalledProcessError):
        return {"commit": None, "src_dirty": None}


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, default=DEFAULT_BINARY)
    parser.add_argument("--images", type=Path, nargs="*")
    parser.add_argument("--repeats", type=int, default=20)
    parser.add_argument("--warmups", type=int, default=1)
    parser.add_argument("--report", type=Path, default=DEFAULT_REPORT)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    binary = resolve_path(args.binary)
    if not binary.is_file() or not binary.stat().st_mode & 0o111:
        print(f"benchmark binary is missing or not executable: {binary}", file=sys.stderr)
        return 2
    if args.repeats < 1 or args.warmups < 0:
        print("--repeats must be positive and --warmups cannot be negative", file=sys.stderr)
        return 2

    image_args = args.images or sorted(DEFAULT_FIXTURES.glob("*.png"))
    images = [resolve_path(image) for image in image_args]
    missing = [image for image in images if not image.is_file()]
    if not images or missing:
        print(f"missing PNG fixtures: {', '.join(map(str, missing or images))}", file=sys.stderr)
        return 2

    cases = []
    try:
        with tempfile.TemporaryDirectory(prefix="dwl-pixel-form-bench-") as temp_dir:
            temp_root = Path(temp_dir)
            for image in images:
                for warmup in range(args.warmups):
                    run_one(binary, image, temp_root / f"{image.stem}.warmup-{warmup}.json")
                samples = [
                    run_one(binary, image, temp_root / f"{image.stem}.{index}.json")
                    for index in range(args.repeats)
                ]
                cases.append(
                    {
                        "image": str(image),
                        "input_size_bytes": image.stat().st_size,
                        **summarize(samples, image.stat().st_size),
                    }
                )
    except (OSError, RuntimeError) as error:
        print(f"benchmark failed: {error}", file=sys.stderr)
        return 1

    report = {
        "schema_version": 1,
        "benchmark": "dwl-pixel-form",
        "timestamp_utc": datetime.now(timezone.utc).isoformat(),
        "platform": platform.platform(),
        "source_revision": source_revision(),
        "binary": str(binary),
        "warmups_per_image": args.warmups,
        "cases": cases,
    }
    report_path = resolve_path(args.report)
    try:
        report_path.parent.mkdir(parents=True, exist_ok=True)
        report_path.write_text(
            json.dumps(report, ensure_ascii=False, indent=2) + "\n",
            encoding="utf-8",
        )
    except OSError as error:
        print(f"could not write report {report_path}: {error}", file=sys.stderr)
        return 1
    print(json.dumps(report, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
