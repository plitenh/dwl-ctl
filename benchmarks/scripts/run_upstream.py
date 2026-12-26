#!/usr/bin/env python3
"""Run upstream SGLang benchmarks selected by benchmarks/upstream_benchmarks.json.

The project does not reimplement SGLang benchmark metrics. Each manifest entry
points at a module already shipped in the SGLang submodule, such as
``sglang.benchmark.server_traffic``, ``model_batch``, or ``server_batch``.
Set SGLANG_PYTHON and SGLANG_MODEL_PATH before running with --run.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import pathlib
import re
import signal
import subprocess
import sys
import time
import urllib.error
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[2]
DEFAULT_MANIFEST = ROOT / "benchmarks" / "upstream_benchmarks.json"
DEFAULT_OUTPUT_DIR = ROOT / "artifacts" / "benchmarks"

_PLACEHOLDER = re.compile(r"\$\{([A-Z0-9_]+)\}")


def python_path() -> str:
    configured = os.environ.get("SGLANG_PYTHON")
    if configured:
        return configured
    default = ROOT / ".venv-sglang" / "bin" / "python"
    return str(default) if default.exists() else "python3"


def default_base_url(manifest: dict) -> str:
    port = manifest.get("server", {}).get("port", 30000)
    return f"http://127.0.0.1:{port}"


def expand(value: str, manifest: dict, output_dir: pathlib.Path) -> str:
    defaults = {
        "SGLANG_MODEL_PATH": os.environ.get("SGLANG_MODEL_PATH", ""),
        "SGLANG_PYTHON": python_path(),
        "SGLANG_BASE_URL": os.environ.get(
            "SGLANG_BASE_URL", default_base_url(manifest)
        ),
        "SGLANG_BENCH_OUTPUT_DIR": str(output_dir),
    }
    return _PLACEHOLDER.sub(lambda match: defaults.get(match.group(1), ""), value)


def expand_args(
    values: list[str], manifest: dict, output_dir: pathlib.Path
) -> list[str]:
    return [expand(value, manifest, output_dir) for value in values]


def load_manifest(path: pathlib.Path) -> dict:
    with path.open(encoding="utf-8") as stream:
        manifest = json.load(stream)
    if not isinstance(manifest, dict):
        raise ValueError(f"manifest must be a JSON object: {path}")
    return manifest


def validate_manifest(manifest: dict, source: str = "<manifest>") -> list[str]:
    errors: list[str] = []

    def error(message: str) -> None:
        errors.append(f"{source}: {message}")

    if manifest.get("version") != 1:
        error("version must be 1")

    server = manifest.get("server", {})
    if not isinstance(server, dict):
        error("server must be an object")
    else:
        if not isinstance(server.get("module"), str) or not server["module"]:
            error("server.module must be a non-empty string")
        if not isinstance(server.get("host"), str) or not server["host"]:
            error("server.host must be a non-empty string")
        if not isinstance(server.get("port"), int) or not (1 <= server.get("port", 0) <= 65535):
            error("server.port must be 1..65535")
        if not isinstance(server.get("ready_timeout_sec"), int) or server.get("ready_timeout_sec", 0) <= 0:
            error("server.ready_timeout_sec must be a positive integer")
        server_args = server.get("args", [])
        if not isinstance(server_args, list) or any(not isinstance(arg, str) for arg in server_args):
            error("server.args must be a list of strings")

    entries = manifest.get("entries")
    if not isinstance(entries, list) or not entries:
        error("entries must be a non-empty list")
        return errors

    seen_ids: set[str] = set()
    for index, entry in enumerate(entries):
        prefix = f"entries[{index}]"
        if not isinstance(entry, dict):
            error(f"{prefix} must be an object")
            continue
        entry_id = entry.get("id")
        if not isinstance(entry_id, str) or not entry_id:
            error(f"{prefix}.id must be a non-empty string")
        elif entry_id in seen_ids:
            error(f"{prefix}.id duplicates {entry_id!r}")
        else:
            seen_ids.add(entry_id)
        if not isinstance(entry.get("module"), str) or not entry["module"]:
            error(f"{prefix}.module must be a non-empty string")
        if "start_server" in entry and not isinstance(entry.get("start_server"), bool):
            error(f"{prefix}.start_server must be a boolean")
        for key in ("args", "server_args", "server_override_args"):
            if key in entry and (
                not isinstance(entry.get(key), list)
                or any(not isinstance(arg, str) for arg in entry[key])
            ):
                error(f"{prefix}.{key} must be a list of strings")
        if not isinstance(entry.get("args"), list) or not entry["args"]:
            error(f"{prefix}.args must be a non-empty list")

    return errors


def server_command(
    manifest: dict, python: str, entry: dict | None = None
) -> list[str]:
    server = manifest["server"]
    model = os.environ.get("SGLANG_MODEL_PATH")
    if not model:
        raise RuntimeError("set SGLANG_MODEL_PATH before starting the server")
    server_args = list(server.get("args", []))
    if entry:
        server_args.extend(entry.get("server_override_args", []))
    command = [
        python,
        "-m",
        server["module"],
        "--model-path",
        model,
        "--host",
        server["host"],
        "--port",
        str(server["port"]),
        *server_args,
    ]
    return command


def module_command(
    entry: dict, manifest: dict, python: str, output_dir: pathlib.Path
) -> list[str]:
    command = [python, "-m", entry["module"]]
    command.extend(expand_args(entry.get("server_args", []), manifest, output_dir))
    command.extend(expand_args(entry["args"], manifest, output_dir))
    return command


def health_ok(url: str) -> bool:
    try:
        with urllib.request.urlopen(url, timeout=2) as response:
            return 200 <= response.status < 300
    except (OSError, urllib.error.URLError):
        return False


def wait_until_healthy(manifest: dict, process: subprocess.Popen) -> None:
    server = manifest["server"]
    deadline = time.monotonic() + server["ready_timeout_sec"]
    health_url = f"http://127.0.0.1:{server['port']}/health"
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError(
                f"server exited before healthy, returncode={process.returncode}"
            )
        if health_ok(health_url):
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


def run_entry(
    entry: dict,
    manifest: dict,
    output_dir: pathlib.Path,
    python: str,
    start_server: bool,
) -> int:
    command = module_command(entry, manifest, python, output_dir)
    print(f"[benchmark] {entry['id']}: {' '.join(command)}")

    if start_server and entry.get("start_server"):
        server = server_command(manifest, python, entry)
        stamp = dt.datetime.now(dt.timezone.utc).strftime("%Y%m%dT%H%M%SZ")
        log_path = output_dir / f"{entry['id']}.{stamp}.server.log"
        log_path.parent.mkdir(parents=True, exist_ok=True)
        print(f"starting server: {' '.join(server)} > {log_path}")
        process = subprocess.Popen(
            server, stdout=log_path.open("wb"), stderr=subprocess.STDOUT
        )
        try:
            wait_until_healthy(manifest, process)
            print("server healthy")
            subprocess.run(command, check=True)
        finally:
            stop_process(process)
    else:
        if entry.get("start_server"):
            print("using already-running server; set SGLANG_START_SERVER=1 to launch it")
        subprocess.run(command, check=True)
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--manifest", type=pathlib.Path, default=DEFAULT_MANIFEST)
    parser.add_argument(
        "--output-dir",
        type=pathlib.Path,
        default=pathlib.Path(
            os.environ.get("SGLANG_BENCH_OUTPUT_DIR", str(DEFAULT_OUTPUT_DIR))
        ),
    )
    parser.add_argument("--validate-only", action="store_true")
    parser.add_argument("--run", action="store_true")
    args = parser.parse_args(argv)

    manifest = load_manifest(args.manifest)
    errors = validate_manifest(manifest, str(args.manifest))
    if errors:
        for error in errors:
            print(error, file=sys.stderr)
        return 2

    output_dir = args.output_dir.resolve()
    output_dir.mkdir(parents=True, exist_ok=True)
    python = python_path()
    entries = manifest["entries"]

    if args.validate_only:
        for entry in entries:
            print(f"ok {entry['id']} ({entry.get('module')})")
        return 0

    if not args.run:
        print(f"dry-run with {python}")
        for entry in entries:
            print(f"[{entry['id']}] {' '.join(module_command(entry, manifest, python, output_dir))}")
        return 0

    start_server = os.environ.get("SGLANG_START_SERVER") == "1"
    for entry in entries:
        run_entry(entry, manifest, output_dir, python, start_server)
    return 0


if __name__ == "__main__":
    sys.exit(main())
