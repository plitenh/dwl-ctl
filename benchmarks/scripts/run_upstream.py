#!/usr/bin/env python3
"""Run upstream SGLang benchmarks selected by benchmarks/upstream_benchmarks.json.

Preview or execute the same per-entry commands. Model profiles select local
launch arguments. Runtime observations are recorded separately from requests.
See benchmarks/README.md for offline validation and server ownership.
"""

from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import os
import pathlib
import re
import shlex
import signal
import subprocess
import sys
import time
import urllib.error
import urllib.request
import uuid
from dataclasses import dataclass

if __package__:
    from .benchmark_results import UNKNOWN, ResultTarget, collect_results, log_evidence
else:
    from benchmark_results import UNKNOWN, ResultTarget, collect_results, log_evidence

ROOT = pathlib.Path(__file__).resolve().parents[2]
DEFAULT_MANIFEST = ROOT / "benchmarks" / "upstream_benchmarks.json"
DEFAULT_OUTPUT_DIR = ROOT / "artifacts" / "benchmarks"

BATCH = "sglang.benchmark.model_batch"
SERVER_BATCH = "sglang.benchmark.server_batch"
TRAFFIC = "sglang.benchmark.server_traffic"
# Dispatch deprecated SGLang shims by behavior, preserving the user's -m argument.
ALIASES = {
    "sglang.benchmark.one_batch": BATCH,
    "sglang.benchmark.one_batch_server": SERVER_BATCH,
    "sglang.benchmark.serving": TRAFFIC,
}
MODEL_PLACEHOLDER = "${SGLANG_MODEL_PATH}"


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
        "SGLANG_MODEL_PATH": os.environ.get("SGLANG_MODEL_PATH") or MODEL_PLACEHOLDER,
        "SGLANG_PYTHON": python_path(),
        "SGLANG_BASE_URL": os.environ.get("SGLANG_BASE_URL", default_base_url(manifest)),
        "SGLANG_BENCH_OUTPUT_DIR": str(output_dir),
    }
    return _PLACEHOLDER.sub(lambda match: defaults.get(match.group(1), ""), value)


def expand_args(values: list[str], manifest: dict, output_dir: pathlib.Path) -> list[str]:
    return [expand(value, manifest, output_dir) for value in values]


def load_manifest(path: pathlib.Path) -> dict:
    with path.open(encoding="utf-8") as stream:
        manifest = json.load(stream)
    if isinstance(manifest, dict):
        return manifest
    raise ValueError(f"manifest must be a JSON object: {path}")


def validate_manifest(manifest: dict, source: str = "<manifest>") -> list[str]:
    errors: list[str] = []

    def error(message: str) -> None:
        errors.append(f"{source}: {message}")

    if manifest.get("version") != 1:
        error("version must be 1")

    profiles = manifest.get("model_profiles", {})
    if not isinstance(profiles, dict):
        error("model_profiles must be an object")
    else:
        for name, profile in profiles.items():
            if not isinstance(name, str) or not name.strip() or not isinstance(profile, dict):
                error(f"invalid model profile {name!r}")
                continue
            for key in ("model", "revision"):
                value = profile.get(key)
                if not isinstance(value, str) or not value.strip():
                    error(f"profile {name!r} needs a non-empty {key}")
            if profile.get("requested_quantization") not in ("gptq", "awq"):
                error(f"profile {name!r} needs requested_quantization gptq or awq")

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
        if (
            not isinstance(server.get("ready_timeout_sec"), int)
            or server.get("ready_timeout_sec", 0) <= 0
        ):
            error("server.ready_timeout_sec must be a positive integer")
        server_args = server.get("args", [])
        if not isinstance(server_args, list) or any(
            not isinstance(arg, str) for arg in server_args
        ):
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


def server_command(manifest: dict, python: str, entry: dict | None = None) -> list[str]:
    server = manifest["server"]
    model = os.environ.get("SGLANG_MODEL_PATH") or MODEL_PLACEHOLDER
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


def module_command(entry: dict, manifest: dict, python: str, output_dir: pathlib.Path) -> list[str]:
    command = [python, "-m", entry["module"]]
    command.extend(expand_args(entry.get("server_args", []), manifest, output_dir))
    command.extend(expand_args(entry["args"], manifest, output_dir))
    return command


@dataclass(frozen=True)
class EntryPlan:
    entry_id: str
    mode: str
    module_argv: list[str]
    server_argv: list[str] | None
    endpoint: str | None
    requested_quantization: str | None
    launch_quantization: str | None
    target: ResultTarget | None


def option(argv: list[str], name: str) -> str | None:
    """Read the last explicit value, including --name=value."""
    for i in range(len(argv) - 1, 2, -1):
        if argv[i].startswith(name + "="):
            return argv[i].split("=", 1)[1]
        if argv[i] == name:
            return argv[i + 1] if i + 1 < len(argv) else ""
    return None


def replace_flag(argv: list[str], flag: str, value: str | None) -> list[str]:
    """Set one model option, or omit it when the endpoint owns that option."""
    replacement = [flag, value] if value is not None else []
    positions = [
        i for i, arg in enumerate(argv[3:], 3) if arg == flag or arg.startswith(flag + "=")
    ]
    if len(positions) > 1:
        raise ValueError(f"multiple {flag} options")
    if not positions:
        return [*argv, *replacement]
    i = positions[0]
    previous = option(argv, flag)
    if not previous or not previous.strip() or previous.startswith("-"):
        raise ValueError(f"{flag} needs a value")
    end = i + (2 if argv[i] == flag else 1)
    return [*argv[:i], *replacement, *argv[end:]]


def resolve_mode(module: str, command: list[str], managed: bool) -> tuple[str, str | None]:
    """Distinguish modules that load a model from clients of an endpoint."""
    url = option(command, "--base-url")
    if managed and module in (BATCH, SERVER_BATCH):
        raise ValueError("batch modules cannot also request a runner-managed server")
    if module == BATCH:
        return "model_batch", None
    if not url and module in (TRAFFIC, SERVER_BATCH):
        host, port = option(command, "--host"), option(command, "--port")
        if host and port:
            url = f"http://{host}:{port}"
        if module == SERVER_BATCH:
            return "server_batch", url
    if managed:
        return "managed", url
    return ("existing" if url or module == TRAFFIC else "module"), url


def check_managed_target(launch: list[str], endpoint: str | None, manifest: dict) -> None:
    # The client must identify the same origin that wait_until_healthy probes.
    # Never guess the port from a backend name.
    expected = default_base_url(manifest)
    if endpoint != expected:
        raise ValueError(f"managed client must use --base-url {expected}")
    if option(launch, "--host") not in ("127.0.0.1", "0.0.0.0") or option(launch, "--port") != str(
        manifest["server"]["port"]
    ):
        raise ValueError("managed server must listen on the IPv4 health check address and port")
    if not (option(launch, "--model-path") or "").strip():
        raise ValueError("provide a non-empty server model path")


def plan_entry(
    entry: dict,
    manifest: dict,
    python: str,
    output_dir: pathlib.Path,
    start_server: bool,
    quant: str | None,
    execute: bool,
) -> EntryPlan:
    module = ALIASES.get(entry["module"], entry["module"])
    command = module_command(entry, manifest, python, output_dir)
    mode, endpoint = resolve_mode(
        module, command, start_server and entry.get("start_server", False)
    )
    launch = None
    passed = None

    if mode in ("model_batch", "server_batch"):
        if quant:
            command = replace_flag(command, "--quantization", quant)
        passed = option(command, "--quantization")
        model = option(command, "--model-path") or option(command, "--model")
        if execute and (not model or not model.strip() or model.startswith("--")):
            raise ValueError("provide --model-path or set SGLANG_MODEL_PATH")
    elif quant and module == SERVER_BATCH:
        # Even with --base-url, upstream resolves local weights if supplied.
        for flag in ("--model", "--model-path", "--quantization"):
            command = replace_flag(command, flag, None)
    elif quant and module == TRAFFIC and option(command, "--quantization") is not None:
        raise ValueError("traffic client cannot take --quantization")

    if mode == "managed" or (quant and entry.get("start_server")):
        # Validate overrides even when the selected run reuses an endpoint.
        server = server_command(manifest, python, entry)
        if quant:
            server = replace_flag(server, "--quantization", quant)
        if mode == "managed":
            check_managed_target(server, endpoint, manifest)
            launch = server
            passed = option(launch, "--quantization")

    if execute and any(MODEL_PLACEHOLDER in arg for arg in command + (launch or [])):
        raise ValueError("set SGLANG_MODEL_PATH before running")
    return EntryPlan(
        entry["id"],
        mode,
        command,
        launch,
        endpoint,
        quant or passed,
        passed,
        result_target(module, command),
    )


def result_target(module: str, argv: list[str]) -> ResultTarget | None:
    if module in (BATCH, SERVER_BATCH):
        filename = option(argv, "--result-filename")
        if filename is None:
            filename = "result.jsonl"
        if filename:
            return ResultTarget(
                pathlib.Path(filename),
                "batch",
                {"run_name": option(argv, "--run-name") or "default"},
            )
    if filename := option(argv, "--output-file"):
        path = pathlib.Path(filename)
        if module != TRAFFIC:
            return ResultTarget(path, "file")
        # Only check identity fields that can be compared to the output row.
        identity = {"tag": option(argv, "--tag")}
        for key in (
            "backend",
            "dataset_name",
            "max_concurrency",
            "gsp_num_groups",
            "gsp_prompts_per_group",
        ):
            if (value := option(argv, "--" + key.replace("_", "-"))) is not None:
                identity[key] = value
        return ResultTarget(path, "traffic", identity)
    if folder := option(argv, "--out-dir"):
        return ResultTarget(pathlib.Path(folder).expanduser(), "directory")
    return None


def build_plan(
    manifest: dict,
    profile_name: str | None,
    output_dir: pathlib.Path,
    execute: bool = False,
) -> list[EntryPlan]:
    errors = validate_manifest(manifest)
    if errors:
        raise ValueError("\n".join(errors))
    profiles = manifest.get("model_profiles", {})
    if profile_name is not None and profile_name not in profiles:
        raise ValueError(f"unknown model profile {profile_name!r}")
    profile = profiles.get(profile_name, {})
    quant = profile.get("requested_quantization")
    python = python_path()
    start = os.environ.get("SGLANG_START_SERVER") == "1"
    plans = []
    for entry in manifest["entries"]:
        try:
            plans.append(plan_entry(entry, manifest, python, output_dir, start, quant, execute))
        except ValueError as exc:
            raise ValueError(f"{entry['id']}: {exc}") from exc
    return plans


def public_url(value: str) -> str:
    return re.sub(r"(://)[^/]*@", r"\1", value.split("?")[0].split("#")[0])


_PRIVATE = re.compile(r"key|(?:^|-)token$|password|secret|header|authorization", re.IGNORECASE)
_OUTPUT_PATHS = {"--output-file", "--result-filename", "--out-dir"}


def public_argv(argv: list[str], *, for_digest: bool = False) -> list[str]:
    """Sanitize copies for display and hashing, never the executed arguments."""
    visible = []
    args = iter(argv)
    private = False
    for arg in args:
        if arg.startswith("--"):
            name, sep, _ = arg.partition("=")
            private = bool(_PRIVATE.search(name))
            if for_digest and name in _OUTPUT_PATHS:
                # Each output flag consumes one value. Preserve subsequent positionals.
                if not sep:
                    next(args, None)
                visible.append(name)
                continue
            if private:
                visible.append(name + ("=<redacted>" if sep else ""))
                private = not sep
                continue
        if private:
            arg = "<redacted>"
        elif "://" in arg:
            arg = public_url(arg)
        visible.append(arg)
    return visible


def digest(value: object) -> str:
    # Match the manifest serialization used in ci/validation/cases.py.
    return hashlib.sha256(json.dumps(value, sort_keys=True).encode()).hexdigest()


def plan_digest(plan: EntryPlan) -> str:
    return digest(
        {
            "mode": plan.mode,
            "server": public_argv(plan.server_argv or [], for_digest=True),
            "module": public_argv(plan.module_argv, for_digest=True),
        }
    )


def show_plan(plan: EntryPlan) -> None:
    if plan.mode == "existing":
        print(f"{plan.entry_id}: existing endpoint (no server configuration applied)")
    if plan.server_argv:
        print(f"[{plan.entry_id}:server] {shlex.join(public_argv(plan.server_argv))}")
    print(f"[{plan.entry_id}] {shlex.join(public_argv(plan.module_argv))}")


def health_ok(url: str) -> bool:
    try:
        with urllib.request.urlopen(url, timeout=2) as response:
            return 200 <= response.status < 300
    except (OSError, urllib.error.URLError):
        return False


def wait_until_healthy(manifest: dict, process: subprocess.Popen) -> None:
    server = manifest["server"]
    deadline = time.monotonic() + server["ready_timeout_sec"]
    health_url = default_base_url(manifest) + "/health"
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError(f"server exited before healthy, returncode={process.returncode}")
        if health_ok(health_url) and process.poll() is None:
            return
        time.sleep(2)
    raise TimeoutError(f"server did not become healthy within {server['ready_timeout_sec']}s")


def stop_process(process: subprocess.Popen | None) -> None:
    if process is None or process.poll() is not None:
        return
    process.send_signal(signal.SIGINT)
    try:
        process.wait(timeout=30)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait(timeout=10)


def run_module(plan: EntryPlan) -> tuple[int, dict]:
    if plan.mode not in ("model_batch", "server_batch"):
        return subprocess.run(plan.module_argv, check=False).returncode, {}

    # Batch modules manage their own workers. Keep their console output.
    with subprocess.Popen(
        plan.module_argv,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        errors="replace",
    ) as child:

        def lines():
            for line in child.stdout:
                sys.stdout.write(line)
                yield line

        evidence = log_evidence(lines(), plan.launch_quantization)
        return child.wait(), evidence


def run_entry(plan: EntryPlan, manifest: dict, output_dir: pathlib.Path, record: dict) -> dict:
    process = None
    try:
        if plan.server_argv:
            if health_ok(default_base_url(manifest) + "/health"):
                raise RuntimeError("managed endpoint already serves a healthy server")
            key = re.sub(r"[^a-zA-Z0-9_.-]", "_", plan.entry_id)
            stamp = dt.datetime.now(dt.UTC).strftime("%Y%m%dT%H%M%S%fZ")
            log_path = output_dir / f"{key}.{stamp}.server.log"
            with log_path.open("xb") as log:
                process = subprocess.Popen(plan.server_argv, stdout=log, stderr=subprocess.STDOUT)
            record["server_log"] = log_path.name
            try:
                wait_until_healthy(manifest, process)
            except (RuntimeError, TimeoutError):
                record["server_exit_code"] = process.poll()
                raise
        record["exit_code"], evidence = run_module(plan)
    finally:
        stop_process(process)

    if plan.server_argv and record["exit_code"] == 0:
        with log_path.open(errors="replace") as log:
            evidence = log_evidence(log, plan.launch_quantization)
    return evidence


def attributable(plan: EntryPlan, record: dict) -> bool:
    """A model-level claim needs one attributable worker and a successful run."""
    model_args = plan.server_argv or plan.module_argv
    return (
        record["exit_code"] == 0
        and record["configuration_match"] is not False
        and option(model_args, "--load-format") != "dummy"
        and not any(arg.startswith("--speculative-") for arg in model_args[3:])
    )


def measure(plan: EntryPlan, manifest: dict, output_dir: pathlib.Path, record: dict) -> None:
    before = plan.target.snapshot() if plan.target else {}
    evidence = run_entry(plan, manifest, output_dir, record)
    if plan.target:
        collect_results(record, plan.target, before, output_dir)
    if evidence and (evidence.get("server_reused") or attributable(plan, record)):
        record.update(evidence)
        record["evidence_source"].append("server_log" if plan.server_argv else "module_log")


def initial_record(plan: EntryPlan, run: dict) -> dict:
    return {
        **run,
        "entry_id": plan.entry_id,
        "plan_sha256": plan_digest(plan),
        "mode": plan.mode,
        "endpoint": public_url(plan.endpoint) if plan.endpoint else None,
        "requested_quantization": plan.requested_quantization,
        "launch_quantization": plan.launch_quantization,
        "reported_quantization": UNKNOWN,
        "effective_backend": UNKNOWN,
        "fallback": UNKNOWN,
        "configuration_match": UNKNOWN,
        "server_reused": True if plan.mode == "existing" else UNKNOWN,
        "evidence_source": [],
        "artifacts": [],
        "exit_code": None,
        "completed": None,
        "result_status": "unverified",
    }


def execute(
    plans: list[EntryPlan], manifest: dict, args: argparse.Namespace, output_dir: pathlib.Path
) -> int:
    directory = output_dir / "metadata"
    directory.mkdir(parents=True, exist_ok=True)
    run_id = uuid.uuid4().hex
    profile = manifest.get("model_profiles", {}).get(args.model_profile, {})
    run = {
        "run_id": run_id,
        "manifest": args.manifest.name,
        "manifest_sha256": digest(manifest),
        "profile": args.model_profile,
        "model": profile.get("model"),
        "revision": profile.get("revision"),
    }
    with (directory / f"{run_id}.jsonl").open("x", encoding="utf-8") as report:
        for plan in plans:
            show_plan(plan)
            record = initial_record(plan, run)
            try:
                measure(plan, manifest, output_dir, record)
            except (OSError, RuntimeError, ValueError) as exc:
                record["error"] = type(exc).__name__
                print(f"{plan.entry_id}: {exc}", file=sys.stderr)
            finally:
                failed = record["exit_code"] != 0 or "error" in record
                record["status"] = "failed" if failed else "success"
                if failed:
                    record["result_status"] = "incomplete"
                print(json.dumps(record), file=report, flush=True)
            if failed:
                return record["exit_code"] or 1
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--manifest", type=pathlib.Path, default=DEFAULT_MANIFEST)
    parser.add_argument(
        "--output-dir",
        type=pathlib.Path,
        default=pathlib.Path(os.environ.get("SGLANG_BENCH_OUTPUT_DIR", str(DEFAULT_OUTPUT_DIR))),
    )
    parser.add_argument("--model-profile", help="Select a named model profile from the manifest")
    parser.add_argument("--validate-only", action="store_true")
    parser.add_argument("--run", action="store_true")
    args = parser.parse_args(argv)

    try:
        manifest = load_manifest(args.manifest)
        output_dir = args.output_dir.resolve()
        plans = build_plan(
            manifest, args.model_profile, output_dir, args.run and not args.validate_only
        )
    except (ValueError, OSError) as exc:
        print(f"{args.manifest}: {exc}", file=sys.stderr)
        return 2

    if args.validate_only:
        for entry in manifest["entries"]:
            print(f"ok {entry['id']} ({entry['module']})")
        return 0

    if not args.run:
        print("dry-run: effective_backend=unknown fallback=unknown")
        if args.model_profile:
            print(
                f"profile={args.model_profile} requested_quantization={plans[0].requested_quantization}"
            )
        for plan in plans:
            show_plan(plan)
        return 0

    return execute(plans, manifest, args, output_dir)


if __name__ == "__main__":
    sys.exit(main())
