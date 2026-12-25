#!/usr/bin/env python3
"""Run one benchmark case against an SGLang server.

The script is intentionally GPU-agnostic. It expects an already-provisioned
ROCm/CUDA SGLang environment through SGLANG_PYTHON, or the local flake venv.
Use --start-server to launch and terminate the model server for the case.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import pathlib
import signal
import subprocess
import sys
import time
import urllib.error
import urllib.request

from validate_cases import load_cases, validate_case

ROOT = pathlib.Path(__file__).resolve().parents[2]

BENCH_FLAG_MAP = {
    "num_prompts": "--num-prompts",
    "random_input_len": "--random-input-len",
    "random_output_len": "--random-output-len",
    "random_range_ratio": "--random-range-ratio",
    "request_rate": "--request-rate",
    "max_concurrency": "--max-concurrency",
    "warmup_requests": "--warmup-requests",
    "gsp_num_groups": "--gsp-num-groups",
    "gsp_prompts_per_group": "--gsp-prompts-per-group",
    "gsp_system_prompt_len": "--gsp-system-prompt-len",
    "gsp_question_len": "--gsp-question-len",
    "gsp_output_len": "--gsp-output-len",
    "gsp_range_ratio": "--gsp-range-ratio",
    "gsp_group_distribution": "--gsp-group-distribution",
    "gsp_zipf_alpha": "--gsp-zipf-alpha",
}


def python_path() -> str:
    configured = os.environ.get("SGLANG_PYTHON")
    if configured:
        return configured
    default = ROOT / ".venv-sglang" / "bin" / "python"
    return str(default) if default.exists() else "python3"


def model_path(case: dict) -> str:
    env_name = case["model"].get("path_env") or "SGLANG_MODEL_PATH"
    configured = os.environ.get(env_name)
    if configured:
        return configured
    fallback = case["model"].get("default_path") or ""
    if not fallback:
        raise RuntimeError(
            f"set {env_name} or model.default_path in case {case['id']}"
        )
    return fallback


def server_command(case: dict, python: str, model: str) -> list[str]:
    server = case["server"]
    command = [
        python,
        "-m",
        "sglang.launch_server",
        "--model-path",
        model,
        "--host",
        server["host"],
        "--port",
        str(server["port"]),
        "--quantization",
        case["model"]["quantization"],
        *server["extra_args"],
    ]
    return command


def benchmark_command(
    case: dict, python: str, base_url: str, output_file: pathlib.Path
) -> list[str]:
    benchmark = case["benchmark"]
    command = [
        python,
        "-m",
        "sglang.benchmark.server_traffic",
        "--backend",
        benchmark["backend"],
        "--base-url",
        base_url,
        "--output-file",
        str(output_file),
    ]
    for key, flag in BENCH_FLAG_MAP.items():
        if key not in benchmark:
            continue
        value = benchmark[key]
        if isinstance(value, bool):
            if value:
                command.append(flag)
        elif value is not None:
            command.extend([flag, str(value)])
    if benchmark.get("output_details"):
        command.append("--output-details")
    return command


def health_ok(host: str, port: int) -> bool:
    url = f"http://{host}:{port}/health"
    try:
        with urllib.request.urlopen(url, timeout=2) as response:
            return 200 <= response.status < 300
    except (OSError, urllib.error.URLError):
        return False


def wait_until_healthy(case: dict, process: subprocess.Popen) -> None:
    server = case["server"]
    deadline = time.monotonic() + server["ready_timeout_sec"]
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError(
                f"server exited before healthy, returncode={process.returncode}"
            )
        if health_ok("127.0.0.1", server["port"]):
            return
        time.sleep(2)
    raise TimeoutError(
        f"server did not become healthy within {server['ready_timeout_sec']}s"
    )


def stop_process(process: subprocess.Popen | None) -> None:
    if process is None or process.poll() is not None:
        return
    process.send_signal(signal.SIGINT)
    try:
        process.wait(timeout=30)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait(timeout=10)


def summarize_output(output_file: pathlib.Path) -> None:
    records = []
    with output_file.open(encoding="utf-8") as stream:
        for line in stream:
            if line.strip():
                records.append(json.loads(line))
    if not records:
        print(f"no benchmark output written to {output_file}")
        return
    result = records[-1]
    metrics = [
        "request_throughput",
        "output_throughput",
        "total_throughput",
        "mean_ttft_ms",
        "p95_ttft_ms",
        "mean_tpot_ms",
        "p95_tpot_ms",
        "mean_e2e_latency_ms",
        "completed",
    ]
    print(f"case={result.get('tag') or 'benchmark'} dataset={result.get('dataset_name')}")
    for key in metrics:
        if key in result:
            print(f"{key}={result[key]}")
    if result.get("cache_report"):
        print(f"cache_report={json.dumps(result['cache_report'])}")


def run_case(case_path: pathlib.Path, output_dir: pathlib.Path, start_server: bool) -> int:
    case = load_cases(case_path.parent)[case_path]
    errors = validate_case(case, str(case_path))
    if errors:
        for error in errors:
            print(error, file=sys.stderr)
        return 2

    output_dir = output_dir / case["id"]
    output_dir.mkdir(parents=True, exist_ok=True)
    stamp = dt.datetime.now(dt.timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    output_file = output_dir / f"{stamp}.jsonl"

    python = python_path()
    model = model_path(case)
    base_url = f"http://127.0.0.1:{case['server']['port']}"

    process = None
    try:
        if start_server:
            command = server_command(case, python, model)
            log_path = output_dir / f"{stamp}.server.log"
            print(f"starting server: {' '.join(command)} > {log_path}")
            with log_path.open("wb") as log:
                process = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT)
            wait_until_healthy(case, process)
            print("server healthy")

        command = benchmark_command(case, python, base_url, output_file)
        print(f"running benchmark: {' '.join(command)}")
        subprocess.run(command, check=True)
        summarize_output(output_file)
        return 0
    finally:
        stop_process(process)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--case", type=pathlib.Path, required=True)
    parser.add_argument(
        "--output-dir",
        type=pathlib.Path,
        default=ROOT / "artifacts" / "benchmarks",
    )
    parser.add_argument("--start-server", action="store_true")
    args = parser.parse_args(argv)
    return run_case(args.case.resolve(), args.output_dir.resolve(), args.start_server)


if __name__ == "__main__":
    sys.exit(main())
