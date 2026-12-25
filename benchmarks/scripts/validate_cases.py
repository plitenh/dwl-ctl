#!/usr/bin/env python3
"""Validate benchmark case JSON files without touching a GPU."""

from __future__ import annotations

import argparse
import json
import pathlib
import sys

REQUIRED_TOP_KEYS = {"id", "description", "model", "server", "benchmark"}
REQUIRED_MODEL_KEYS = {"path_env", "default_path", "quantization"}
REQUIRED_SERVER_FIELD_TYPES = {
    "host": str,
    "port": int,
    "ready_timeout_sec": int,
    "extra_args": list,
}
ALLOWED_DATASETS = {"random", "generated-shared-prefix"}

DATASET_FIELD_TYPES = {
    "random": {
        "num_prompts": int,
        "random_input_len": int,
        "random_output_len": int,
        "random_range_ratio": (int, float),
    },
    "generated-shared-prefix": {
        "num_prompts": int,
        "gsp_num_groups": int,
        "gsp_prompts_per_group": int,
        "gsp_system_prompt_len": int,
        "gsp_question_len": int,
        "gsp_output_len": int,
        "gsp_range_ratio": (int, float),
        "gsp_group_distribution": str,
    },
}

COMMON_BENCHMARK_FIELDS = {
    "backend": str,
    "dataset_name": str,
    "request_rate": (str, int, float),
    "max_concurrency": int,
    "warmup_requests": int,
    "output_details": bool,
}


def _error(errors: list[str], message: str) -> None:
    errors.append(message)


def _validate_types(
    errors: list[str], obj: dict, fields: dict, prefix: str
) -> None:
    for name, expected in fields.items():
        if name not in obj:
            _error(errors, f"{prefix}.{name} is missing")
            continue
        value = obj[name]
        if value is None:
            continue
        types = expected if isinstance(expected, tuple) else (expected,)
        if not isinstance(value, types) or isinstance(value, bool) and bool not in types:
            expected_names = "|".join(t.__name__ for t in types)
            _error(
                errors,
                f"{prefix}.{name} must be {expected_names}, got {type(value).__name__}",
            )


def validate_case(case: dict, source: str = "<case>") -> list[str]:
    errors: list[str] = []
    if not isinstance(case, dict):
        return [f"{source}: case must be a JSON object"]

    for key in REQUIRED_TOP_KEYS:
        if key not in case:
            _error(errors, f"{source}: missing top-level key {key!r}")

    model = case.get("model", {})
    if isinstance(model, dict):
        for key in REQUIRED_MODEL_KEYS:
            if key not in model:
                _error(errors, f"{source}: model.{key} is missing")
        if model.get("path_env") and not isinstance(model["path_env"], str):
            _error(errors, f"{source}: model.path_env must be a string")
        if model.get("quantization") not in {"gptq", "awq"}:
            _error(errors, f"{source}: model.quantization must be gptq or awq")
    else:
        _error(errors, f"{source}: model must be an object")

    server = case.get("server", {})
    if isinstance(server, dict):
        _validate_types(errors, server, REQUIRED_SERVER_FIELD_TYPES, f"{source}.server")
        if not isinstance(server.get("port"), int) or not (
            1 <= server.get("port", 0) <= 65535
        ):
            _error(errors, f"{source}: server.port must be 1..65535")
        extra_args = server.get("extra_args")
        if not isinstance(extra_args, list) or any(
            not isinstance(arg, str) for arg in extra_args
        ):
            _error(errors, f"{source}: server.extra_args must be a list of strings")
    else:
        _error(errors, f"{source}: server must be an object")

    benchmark = case.get("benchmark", {})
    if isinstance(benchmark, dict):
        _validate_types(
            errors,
            benchmark,
            {**COMMON_BENCHMARK_FIELDS, "num_prompts": int},
            f"{source}.benchmark",
        )
        dataset_name = benchmark.get("dataset_name")
        if dataset_name not in ALLOWED_DATASETS:
            _error(
                errors,
                f"{source}: benchmark.dataset_name must be one of "
                f"{sorted(ALLOWED_DATASETS)}",
            )
        elif dataset_name in DATASET_FIELD_TYPES:
            _validate_types(
                errors,
                benchmark,
                DATASET_FIELD_TYPES[dataset_name],
                f"{source}.benchmark",
            )
        if benchmark.get("num_prompts", 0) <= 0:
            _error(errors, f"{source}: benchmark.num_prompts must be > 0")
        concurrency = benchmark.get("max_concurrency")
        if concurrency is not None and concurrency <= 0:
            _error(errors, f"{source}: benchmark.max_concurrency must be > 0")
    else:
        _error(errors, f"{source}: benchmark must be an object")

    return errors


def load_cases(cases_dir: pathlib.Path) -> dict[pathlib.Path, dict]:
    if not cases_dir.is_dir():
        raise FileNotFoundError(f"cases dir not found: {cases_dir}")
    cases: dict[pathlib.Path, dict] = {}
    for path in sorted(cases_dir.glob("*.json")):
        with path.open(encoding="utf-8") as stream:
            cases[path] = json.load(stream)
    if not cases:
        raise ValueError(f"no *.json cases found in {cases_dir}")
    return cases


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--cases-dir",
        type=pathlib.Path,
        default=pathlib.Path(__file__).resolve().parents[1] / "cases",
    )
    args = parser.parse_args(argv)

    failed = 0
    for path, case in load_cases(args.cases_dir).items():
        errors = validate_case(case, str(path))
        if errors:
            failed += 1
            print(f"{path}:")
            for error in errors:
                print(f"  - {error}")
        else:
            print(f"ok {path.name} ({case.get('id')})")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
