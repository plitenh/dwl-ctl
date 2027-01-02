#!/usr/bin/env python3
"""CPU-only validation cases for dwl-ctl.

These cases do not exercise real ROCm hardware. They lock the assumptions that
later W7900D runs will verify: upstream paths, allowed GPTQ shapes, baseline
server flags, deterministic input generation, and simple cache/roofline models.
"""

from __future__ import annotations

import hashlib
import json
import math
import pathlib
import random
import subprocess
import sys
from collections.abc import Callable
from dataclasses import dataclass
from typing import Any

ROOT = pathlib.Path(__file__).resolve().parents[2]
SGLANG_ROOT = ROOT / "benchmarks" / "cases" / "sglang"
MANIFEST_PATH = ROOT / "benchmarks" / "upstream_benchmarks.json"
DATASET_MANIFEST_PATH = ROOT / "benchmarks" / "cases" / "datasets.json"
GPTQ_TRITON_PATH = (
    SGLANG_ROOT
    / "python"
    / "sglang"
    / "srt"
    / "hardware_backend"
    / "gpu"
    / "quantization"
    / "gptq_triton_kernels.py"
)


@dataclass(frozen=True)
class Case:
    id: str
    layer: str
    weight: int
    fn: Callable[[int, pathlib.Path], dict[str, Any]]


def _load_manifest() -> dict:
    with MANIFEST_PATH.open(encoding="utf-8") as stream:
        return json.load(stream)


def case_layer1_dataset_manifest(seed: int, root: pathlib.Path) -> dict[str, Any]:
    with DATASET_MANIFEST_PATH.open(encoding="utf-8") as stream:
        manifest = json.load(stream)
    if manifest.get("version") != 1:
        raise AssertionError("dataset manifest version must be 1")
    hf = manifest.get("huggingface", [])
    gh = manifest.get("github", [])
    community = manifest.get("community", [])
    if len(hf) != 50:
        raise AssertionError(f"huggingface must contain 50 entries, got {len(hf)}")
    if not gh:
        raise AssertionError("github must contain at least one entry")
    if len(community) != 10:
        raise AssertionError(f"community must contain 10 entries, got {len(community)}")
    urls = [item["url"] for item in hf + gh + community]
    if len(urls) != len(set(urls)):
        raise AssertionError("dataset manifest contains duplicate urls")
    return {"huggingface": len(hf), "github": len(gh), "community": len(community)}


def _flatten_manifest_args(manifest: dict) -> list[str]:
    values = list(manifest["server"].get("args", []))
    for entry in manifest.get("entries", []):
        values.extend(entry.get("server_args", []))
        values.extend(entry.get("server_override_args", []))
        values.extend(entry.get("args", []))
    return values


def case_manifest_deterministic(seed: int, root: pathlib.Path) -> dict[str, Any]:
    first = _load_manifest()
    second = _load_manifest()
    if first != second:
        raise AssertionError("manifest load is not deterministic")
    ids = [entry["id"] for entry in first["entries"]]
    if len(ids) != len(set(ids)):
        raise AssertionError("manifest contains duplicate entry ids")
    digest = hashlib.sha256(
        json.dumps(first, sort_keys=True).encode("utf-8")
    ).hexdigest()
    return {"entries": len(ids), "sha256": digest[:16]}


def case_layer1_baseline_args(seed: int, root: pathlib.Path) -> dict[str, Any]:
    manifest = _load_manifest()
    required = {
        "--attention-backend",
        "--disable-cuda-graph",
        "--mem-fraction-static",
        "--tp-size",
        "--schedule-policy",
        "--chunked-prefill-size",
        "--max-running-requests",
    }
    all_args = " ".join(_flatten_manifest_args(manifest))
    missing = sorted(flag for flag in required if flag not in all_args)
    if missing:
        raise AssertionError(f"manifest is missing baseline flags: {missing}")
    if "--quantization" not in all_args or "gptq" not in all_args:
        raise AssertionError("manifest must serve gptq by default")
    if "--schedule-policy fcfs" not in all_args:
        raise AssertionError("general baseline must use --schedule-policy fcfs")
    if "--chunked-prefill-size 2048" not in all_args:
        raise AssertionError("general baseline must lock --chunked-prefill-size 2048")
    if "--max-running-requests 4" not in all_args:
        raise AssertionError("general baseline must lock --max-running-requests 4")
    return {"required_flags": sorted(required)}


def case_layer1_benchmark_profiles(seed: int, root: pathlib.Path) -> dict[str, Any]:
    # Isolate the recorder's cwd and environment from the parallel CPU checks.
    suite = root / "ci/validation/test_benchmark_profiles.py"
    check = subprocess.run(
        [sys.executable, "-B", str(suite)], check=False, capture_output=True, text=True, timeout=60
    )
    if check.returncode:
        raise AssertionError(check.stderr)
    return {"suite": suite.name}


def case_layer1_gptq_allowlist(seed: int, root: pathlib.Path) -> dict[str, Any]:
    text = GPTQ_TRITON_PATH.read_text(encoding="utf-8")
    required = {
        "SUPPORTED_GROUP_SIZES = {-1, 32, 64, 128, 256}",
        "GPTQ on ROCm without Marlin supports 4-bit weights only",
        "GPTQ on ROCm without Marlin does not support desc_act=True",
    }
    missing = sorted(fragment for fragment in required if fragment not in text)
    if missing:
        raise AssertionError(f"GPTQ ROCm allowlist fragments missing: {missing}")
    return {"allowlist_fragments": len(required)}


def _gptq_dequant_reference(
    qweight: list[int],
    scales: list[float],
    zeros: list[int],
    group_size: int,
    out_features: int,
) -> list[float]:
    """Reference GPTQ W4A16 dequant, shape-matching SGLang's ExLlama repack.

    qweight is laid out as out_features groups of K=8, so the model input
    dimension here is fixed to 8 bits per packed qweight element.
    """
    k_bits = 8
    in_features = len(qweight) * k_bits
    out: list[float] = []
    for row in range(out_features):
        for col in range(in_features):
            group = col // group_size if group_size > 0 else 0
            packed = qweight[col // k_bits]
            nibble = (packed >> (4 * (col % k_bits // 2))) & 0xF
            out.append((nibble - zeros[group]) * scales[group])
    return out


def case_layer2_reference_dequant(seed: int, root: pathlib.Path) -> dict[str, Any]:
    rng = random.Random(seed)
    group_size = 32
    out_features = 2
    qweight = [rng.randrange(256) for _ in range(8)]
    group_count = (len(qweight) * 8 + group_size - 1) // group_size
    scales = [round(rng.uniform(0.1, 1.0), 6) for _ in range(group_count)]
    zeros = [rng.randrange(0, 8) for _ in range(group_count)]
    result = _gptq_dequant_reference(qweight, scales, zeros, group_size, out_features)
    expected_len = len(qweight) * 8 * out_features
    if len(result) != expected_len:
        raise AssertionError(f"reference shape mismatch: {len(result)} != {expected_len}")
    if not all(math.isfinite(value) for value in result):
        raise AssertionError("reference dequant produced non-finite output")
    return {"elements": len(result), "group_size": group_size}


def _radix_cache_sim(seed: int, requests: int, prefix_len: int, unique_len: int) -> float:
    rng = random.Random(seed)
    prefixes: set[str] = set()
    hits = 0
    total_prefix = 0
    for _ in range(requests):
        prefix = "".join(rng.choice("abcdef") for _ in range(prefix_len))
        if prefix in prefixes:
            hits += 1
        prefixes.add(prefix)
        total_prefix += prefix_len
    _ = unique_len
    return hits / max(1, total_prefix)


def case_layer3_radix_cache_sim(seed: int, root: pathlib.Path) -> dict[str, Any]:
    first = _radix_cache_sim(seed, requests=256, prefix_len=32, unique_len=8)
    second = _radix_cache_sim(seed, requests=256, prefix_len=32, unique_len=8)
    if first != second:
        raise AssertionError("radix cache simulation is not deterministic")
    if not 0.0 <= first <= 1.0:
        raise AssertionError(f"invalid cache hit metric: {first}")
    return {"metric": round(first, 6), "requests": 256}


def _gfx1100_roofline(tflops: float, bw_gbps: float, flops: float, bytes_moved: float) -> dict[str, float]:
    if tflops <= 0 or bw_gbps <= 0:
        raise AssertionError("roofline inputs must be positive")
    compute_time = flops / (tflops * 1e12)
    memory_time = bytes_moved / (bw_gbps * 1e9)
    return {
        "compute_time_s": compute_time,
        "memory_time_s": memory_time,
        "bound": "compute" if compute_time >= memory_time else "memory",
    }


def case_layer2_roofline_model(seed: int, root: pathlib.Path) -> dict[str, Any]:
    result = _gfx1100_roofline(
        tflops=48.0,
        bw_gbps=864.0,
        flops=2.0 * 2048 * 4096 * 4096,
        bytes_moved=2 * 2048 * 4096 * 2,
    )
    if result["bound"] != "compute":
        raise AssertionError(f"unexpected roofline classification: {result}")
    return result


CASES: tuple[Case, ...] = (
    Case("manifest-determinism", "layer1", 1, case_manifest_deterministic),
    Case("layer1-baseline-args", "layer1", 2, case_layer1_baseline_args),
    Case("layer1-benchmark-profiles", "layer1", 2, case_layer1_benchmark_profiles),
    Case("layer1-gptq-allowlist", "layer1", 3, case_layer1_gptq_allowlist),
    Case("layer1-dataset-manifest", "layer1", 2, case_layer1_dataset_manifest),
    Case("layer2-reference-dequant", "layer2", 3, case_layer2_reference_dequant),
    Case("layer2-roofline-model", "layer2", 1, case_layer2_roofline_model),
    Case("layer3-radix-cache-sim", "layer3", 2, case_layer3_radix_cache_sim),
)
