"""Offline behavior checks for the benchmark CLI, including child process argv."""

import contextlib
import io
import json
import os
import shlex
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "benchmarks/scripts"))
import run_upstream as runner

# SGLANG_PYTHON stand-in. Capture what crossed the process boundary.
RECORDER = r"""#!/usr/bin/env python3
import json, os, sys
from pathlib import Path

args = sys.argv[1:]
with Path("calls").open("a") as sink:
    print(json.dumps(args), file=sink)
if args[1] == "sglang.launch_server":
    print(os.environ.get("SERVER_LOG", ""))
    sys.exit(int(os.environ.get("SERVER_EXIT", "0")))
if args[1] == "sglang.benchmark.server_batch":
    print(os.environ.get("BATCH_LOG", ""))
elif "--output-file" in args or "--result-filename" in args:
    flag = "--output-file" if "--output-file" in args else "--result-filename"
    with Path(args[args.index(flag) + 1]).open(os.environ.get("WRITE_MODE", "a")) as sink:
        sink.write(os.environ.get("RESULT", ""))
elif "--out-dir" in args:
    folder = Path(args[args.index("--out-dir") + 1])
    folder.mkdir(exist_ok=True, parents=True)
    (folder / "metrics.json").write_text('{"partial": true}')
sys.exit(int(os.environ.get("EXIT_CODE", "0")))
"""


MARLIN_LOG = (
    "Using awq_marlin kernel.\n"
    "Layer 'block.1' is not supported by AWQMarlin. Falling back to unoptimized AWQ kernels."
)


def read_rows(path):
    return [json.loads(line) for line in path.read_text().splitlines()]


def option(argv, flag):
    return argv[argv.index(flag) + 1]


class BenchmarkProfiles(unittest.TestCase):
    def setUp(self):
        work = self.enterContext(tempfile.TemporaryDirectory())
        self.enterContext(contextlib.chdir(work))
        self.program = Path("test python").resolve()
        self.program.write_text(RECORDER)
        self.program.chmod(0o700)
        self.env = {
            "PATH": os.environ["PATH"],
            "SGLANG_BENCH_OUTPUT_DIR": str(Path.cwd()),
            "SGLANG_PYTHON": str(self.program),
            "SGLANG_MODEL_PATH": "test checkpoint",
            "SGLANG_START_SERVER": "1",
        }
        self.manifest = json.loads(runner.DEFAULT_MANIFEST.read_text())
        self.entries = self.manifest["entries"]
        self.manifest["model_profiles"] = {
            q: {"model": "test/" + q, "revision": "rev1", "requested_quantization": q}
            for q in ("gptq", "awq")
        }

    def invoke(self, *argv, code=0):
        Path("manifest.json").write_text(json.dumps(self.manifest))
        out = io.StringIO()
        wait_for_server = runner.wait_until_healthy

        def wait_for_recorder(manifest, process):
            # Success is a stand-in. Exercise the real early-exit path on failure.
            if process.wait(timeout=5):
                wait_for_server(manifest, process)

        with (
            patch.dict(os.environ, self.env, clear=True),
            patch.object(runner, "health_ok", return_value=getattr(self, "occupied", False)),
            patch.object(runner, "wait_until_healthy", side_effect=wait_for_recorder),
            contextlib.redirect_stdout(out),
            contextlib.redirect_stderr(out),
        ):
            result = runner.main(["--manifest", "manifest.json", *argv])
        self.assertEqual(result, code, out.getvalue())
        if "--run" not in argv or code == 2:
            self.assertFalse(Path("calls").exists())
        return out.getvalue()

    def preview(self, *args):
        text = self.invoke(*args)
        return [
            shlex.split(line.split("] ", 1)[1])
            for line in text.splitlines()
            if line.startswith("[")
        ]

    def run_entries(self, *args, code=0):
        directory = Path(self.env["SGLANG_BENCH_OUTPUT_DIR"]) / "metadata"
        before = set(directory.glob("*.jsonl"))
        self.invoke("--run", *args, code=code)
        (report,) = set(directory.glob("*.jsonl")) - before
        return read_rows(report)

    def run_one(self, *args, code=0):
        (record,) = self.run_entries(*args, code=code)
        return record

    def traffic_record(self, **row):
        self.env.update(SGLANG_START_SERVER="0", RESULT=json.dumps(row) + "\n")
        self.manifest["entries"] = [self.entries[4]]
        return self.run_one("--model-profile", "awq")

    def assert_unknown(self, record, *fields):
        for key in fields:
            self.assertEqual(record[key], "unknown", key)

    def test_a1_legacy_flags_and_output_paths(self):
        del self.manifest["model_profiles"]
        flags = self.entries[0]["server_args"]
        flags[flags.index("--quantization") + 1] = "awq"
        argv = self.preview()
        self.assertEqual(option(argv[0], "--quantization"), "awq")
        self.assertEqual(option(argv[1], "--quantization"), "gptq")
        self.assertEqual(
            option(argv[5], "--output-file"), str(Path.cwd() / "server-traffic-random.jsonl")
        )
        self.assertEqual(argv[-2][-2:], ["--max-running-requests", "8"])

    def test_a1_top_level_edit_only_changes_launches(self):
        self.manifest["server"]["args"][1] = "awq"
        for profile, launch in (((), "awq"), (("--model-profile", "gptq"), "gptq")):
            commands = self.preview(*profile)
            self.assertEqual(len(commands), 12)
            for argv in commands:
                if argv[2] == "sglang.benchmark.server_traffic":
                    self.assertNotIn("--quantization", argv)
                else:
                    expected = launch if argv[2] == "sglang.launch_server" else "gptq"
                    self.assertEqual(option(argv, "--quantization"), expected)

    def test_a2_upstream_aliases_preserve_original_module(self):
        for index, alias in ((1, "one_batch"), (2, "one_batch_server"), (4, "serving")):
            with self.subTest(alias=alias):
                module = "sglang.benchmark." + alias
                self.manifest["entries"] = [dict(self.entries[index], module=module)]
                commands = self.preview("--model-profile", "awq")
                self.assertEqual(commands[-1][2], module)
                self.assertEqual(option(commands[0], "--quantization"), "awq")
                if alias == "serving":
                    self.assertNotIn("--quantization", commands[-1])

    def test_a2_profile_switch_keeps_workloads(self):
        original = self.preview()
        self.assertEqual(len(original), 12)
        for quant in ("gptq", "awq", "gptq"):
            actual = self.preview("--model-profile", quant)
            self.assertEqual(len(actual), 12)
            ids = [e["id"] for e in self.entries for _ in range(2 if e.get("start_server") else 1)]
            for entry_id, old, new in zip(ids, original, actual, strict=True):
                expected = old.copy()
                if old[2] != "sglang.benchmark.server_traffic":
                    self.assertEqual(old.count("--quantization"), 1)
                    self.assertEqual(option(old, "--quantization"), "gptq")
                    expected[expected.index("--quantization") + 1] = quant
                else:
                    self.assertNotIn("--quantization", new)
                self.assertEqual(new, expected, entry_id)

    def test_a2_reuse_same_manifest_without_mutation(self):
        entry = self.entries[0]
        entry["server_args"] += ["--quantization-param-path", "scales"]
        before = json.dumps(self.manifest)
        with patch.dict(os.environ, self.env, clear=True):
            for quant in ("gptq", "awq", "gptq"):
                plan = runner.build_plan(self.manifest, quant, Path.cwd())
                self.assertEqual(option(plan[0].module_argv, "--quantization"), quant)
                self.assertEqual(option(plan[0].module_argv, "--quantization-param-path"), "scales")
                self.assertEqual(json.dumps(self.manifest), before)

    def test_a2_inline_and_missing_option(self):
        for entry, replacement in zip(self.entries[:2], (["--quantization=gptq"], []), strict=True):
            flags = entry["server_args"]
            index = flags.index("--quantization")
            flags[index : index + 2] = replacement
        argv = self.preview("--model-profile", "awq")
        for command in argv[:2]:
            self.assertEqual(option(command, "--quantization"), "awq")
            self.assertFalse(any(a.startswith("--quantization=") for a in command))

    def test_a3_preview_matches_subprocesses(self):
        for start, count, quant in (
            ("1", 12, "awq"),
            ("0", 8, "awq"),
            ("1", 12, "gptq"),
            ("0", 8, "gptq"),
        ):
            self.env["SGLANG_START_SERVER"] = start
            args = ("--model-profile", quant)
            preview = self.preview(*args)
            self.invoke("--run", *args)
            calls = read_rows(Path("calls"))
            self.assertEqual(len(calls), count)
            self.assertEqual([command[1:] for command in preview], calls)
            Path("calls").unlink()

    def test_a3_fingerprints_follow_manifest_and_resolved_arguments(self):
        entry = self.entries[4]
        self.manifest["entries"] = [entry]
        self.manifest["model_profiles"]["candidate"] = self.manifest["model_profiles"]["awq"]

        def run():
            record = self.run_one("--model-profile", "candidate")
            self.assertEqual(record["launch_quantization"], "awq")
            return record["manifest_sha256"], record["plan_sha256"]

        baseline = run()
        self.assertEqual(baseline, run())
        self.manifest = dict(reversed(self.manifest.items()))
        with patch.dict(self.env, SGLANG_BENCH_OUTPUT_DIR=str(Path.cwd() / "rerun")):
            Path("rerun").mkdir()
            self.assertEqual(baseline, run())
        self.env["SGLANG_MODEL_PATH"] = "other checkpoint"
        changed_path = run()
        self.assertEqual(baseline[0], changed_path[0])
        self.assertNotEqual(baseline[1], changed_path[1])
        args = entry["args"]
        args[args.index("--max-concurrency") + 1] = "7"
        changed_load = run()
        self.assertNotEqual(changed_path[0], changed_load[0])
        self.assertNotEqual(changed_path[1], changed_load[1])
        self.assertTrue(all(len(value) == 64 for value in changed_load))

    def test_a3_runner_display_and_metadata_hide_credentials(self):
        self.manifest["entries"] = [self.entries[4]]
        self.env["SGLANG_START_SERVER"] = "0"
        self.env["SGLANG_BASE_URL"] = "http://user:private-value@localhost:30000/?k=private-value"
        self.entries[4]["args"] += ["--api-key", "private-value", "--header=private-value"]
        preview = self.invoke()
        console = self.invoke("--run")
        self.assertIn("private-value", Path("calls").read_text())
        (report,) = Path("metadata").glob("*.jsonl")
        self.assertNotIn("private-value", preview + console + report.read_text())
        first = json.loads(report.read_text())
        self.entries[4]["args"][-2:] = ["changed-secret", "--header=another-secret"]
        self.env["SGLANG_BASE_URL"] = "http://localhost:30000/?k=changed-secret"
        second = self.run_one()
        self.assertEqual(first["plan_sha256"], second["plan_sha256"])

    def test_a4_preflight_entire_manifest(self):
        self.assertIn("typo", self.invoke("--run", "--model-profile", "typo", code=2))
        self.entries[-1]["server_override_args"].append("--quantization=gptq")
        for mode in ("--validate-only", "--run"):
            error = self.invoke(mode, "--model-profile", "awq", code=2)
            self.assertIn(self.entries[-1]["id"], error)

    def test_a4_model_path_and_misdirected_endpoint(self):
        del self.env["SGLANG_MODEL_PATH"]
        self.invoke("--validate-only")
        self.assertIn("SGLANG_MODEL_PATH", self.invoke())
        self.invoke("--run", code=2)
        self.env.update(SGLANG_MODEL_PATH="model", SGLANG_BASE_URL="http://elsewhere:30000")
        self.invoke("--run", code=2)

    def test_a4_reject_invalid_profile_and_malformed_flags(self):
        for field, value in (("revision", ""), ("model", None), ("requested_quantization", "q4")):
            with self.subTest(field=field):
                original = self.manifest["model_profiles"]["awq"]
                with patch.dict(original, {field: value}):
                    self.invoke("--validate-only", "--model-profile", "awq", code=2)
        flags = self.entries[0]["server_args"]
        flags[flags.index("--quantization") + 1] = "--missing"
        self.invoke("--model-profile", "awq", "--run", code=2)

    def test_a4_reject_ambiguous_managed_targets(self):
        traffic = self.entries[4]
        for entry in (
            dict(traffic, args=["--backend", "vllm"]),
            dict(traffic, args=["--base-url", "http://[::1]:30000"]),
            dict(traffic, args=["--base-url", "http://127.0.0.1:30000/v1"]),
            dict(self.entries[2], start_server=True),
            dict(self.entries[0], start_server=True),
        ):
            with self.subTest(module=entry["module"], args=entry["args"]):
                self.manifest["entries"] = [entry]
                self.invoke("--run", code=2)

    def test_a5_occupied_port(self):
        self.occupied = True
        self.manifest["entries"] = [self.entries[4]]
        self.assertEqual(self.run_one(code=1)["status"], "failed")
        self.assertFalse(Path("calls").exists())

    def test_a5_explicit_batch_endpoint(self):
        self.manifest["entries"] = [self.entries[2]]
        self.entries[2]["args"] += ["--base-url", "http://localhost:30000"]
        del self.env["SGLANG_MODEL_PATH"]
        record = self.run_one("--model-profile", "awq")
        call = json.loads(Path("calls").read_text())
        self.assertNotIn("--model-path", call)
        self.assertNotIn("--quantization", call)
        self.assertIsNone(record["launch_quantization"])

    def test_a5_reported_config_does_not_prove_fallback(self):
        self.env["BATCH_LOG"] = (
            "WARNING: reusing the server already running at http://localhost:30000\nUsing gptq_marlin kernel."
        )
        self.manifest["entries"] = [self.entries[2], self.entries[4]]
        self.env["SGLANG_START_SERVER"] = "0"
        self.env["RESULT"] = (
            '{"backend":"sglang","completed":128,"server_info":{"quantization":"gptq"}}\n'
        )
        batch, traffic = self.run_entries("--model-profile", "awq")
        self.assertEqual(batch["mode"], "server_batch")
        self.assertIs(batch["server_reused"], True)
        self.assert_unknown(batch, "configuration_match", "effective_backend")
        self.assertEqual(traffic["mode"], "existing")
        self.assertEqual(traffic["requested_quantization"], "awq")
        self.assertIsNone(traffic["launch_quantization"])
        self.assertEqual(traffic["reported_quantization"], "gptq")
        self.assertIs(traffic["configuration_match"], False)
        self.assertEqual(traffic["exit_code"], 0)
        self.assert_unknown(traffic, "fallback", "effective_backend")

    def test_a6_scoped_evidence(self):
        self.env["SERVER_LOG"] = MARLIN_LOG
        self.manifest["entries"] = [self.entries[4]]
        self.manifest["server"]["args"][1] = "awq_marlin"
        self.env["RESULT"] = '{"completed":128,"server_info":{"quantization":"awq_marlin"}}\n'
        record = self.run_one()
        self.assertIs(record["configuration_match"], True)
        self.assertEqual(record["completed"], 128)
        self.assertEqual(record["effective_backend"], "awq_marlin")
        self.assertIs(record["fallback"], True)
        self.assertEqual(record["fallback_events"][0]["layer"], "block.1")
        self.assertEqual(record["fallback_events"][0]["to"], "awq")
        self.assertTrue(record["evidence_source"])

    def test_a6_profile_names_do_not_prove_backend_selection(self):
        self.manifest["entries"] = [self.entries[4]]
        self.env["SERVER_LOG"] = MARLIN_LOG
        for name in ("awq", "gptq"):
            record = self.run_one("--model-profile", name)
            self.assert_unknown(record, "effective_backend", "fallback")

    def test_a6_ambiguous_log_attribution(self):
        self.manifest["entries"] = [self.entries[4]]
        for q, flags in (
            ("gptq", []),
            ("awq_marlin", ["--speculative-draft-model", "other"]),
            ("awq_marlin", ["--speculative-draft-model-path", "other"]),
            ("awq_marlin", ["--speculative-algorithm", "EAGLE"]),
            ("awq_marlin", ["--load-format", "dummy"]),
        ):
            with self.subTest(q=q, flags=flags):
                self.manifest["server"]["args"] = ["--quantization", q, *flags]
                self.env["SERVER_LOG"] = MARLIN_LOG if flags else MARLIN_LOG.splitlines()[-1]
                record = self.run_one()
                self.assert_unknown(record, "effective_backend", "fallback")
                self.assertNotIn("fallback_events", record)

    def test_a6_server_failure_stops_before_client(self):
        self.manifest["entries"] = self.entries[4:6]
        self.env.update(SERVER_EXIT="23", SERVER_LOG=MARLIN_LOG)
        record = self.run_one(code=1)
        self.assertEqual([c[1] for c in read_rows(Path("calls"))], ["sglang.launch_server"])
        self.assertEqual(record["status"], "failed")
        self.assertIsNone(record["exit_code"])
        self.assertEqual(record["server_exit_code"], 23)
        self.assertEqual(record["fallback"], "unknown")

    def test_a6_failed_client_stops_before_next_entry(self):
        self.manifest["entries"] = self.entries[4:6]
        self.env["SERVER_LOG"] = MARLIN_LOG
        self.manifest["server"]["args"][1] = "awq_marlin"
        self.env["EXIT_CODE"] = "7"
        record = self.run_one(code=7)
        self.assertEqual(len(Path("calls").read_text().splitlines()), 2)
        self.assertEqual(record["exit_code"], 7)
        self.assertEqual(record["status"], "failed")
        self.assert_unknown(record, "effective_backend", "fallback")

    def test_a6_observed_count_does_not_imply_completeness(self):
        for count, expected in (
            (0, 0),
            (127, 127),
            (128, 128),
            (None, None),
            (-1, None),
            (True, None),
        ):
            with self.subTest(count=count):
                record = self.traffic_record(completed=count, server_info=None)
                self.assertEqual(record["status"], "success")
                self.assertEqual(record["completed"], expected)
                self.assertEqual(record["result_status"], "unverified")
                self.assert_unknown(record, "reported_quantization", "configuration_match")

    def test_a7_reject_foreign_traffic_rows(self):
        row = {"completed": 128, "server_info": {"quantization": "gptq"}}
        for key, value in (
            ("tag", "other"),
            ("max_concurrency", 99),
            ("dataset_name", "image"),
            ("backend", "vllm"),
        ):
            with self.subTest(key=key):
                record = self.traffic_record(**{**row, key: value})
                self.assertEqual(record["reported_quantization"], "unknown")
                self.assertIsNone(record["completed"])

    def test_a7_serving_alias_collects_traffic_evidence(self):
        self.entries[4]["module"] = "sglang.benchmark.serving"
        record = self.traffic_record(completed=128, server_info={"quantization": "gptq"})
        self.assertIs(record["configuration_match"], False)
        self.assertEqual(record["completed"], 128)

    def test_a7_no_stale_evidence_or_swallowed_failure(self):
        self.manifest["entries"] = [self.entries[4]]
        self.env["SGLANG_START_SERVER"] = "0"
        raw = Path("server-traffic-random.jsonl")
        old = '{"server_info":{"quantization":"stale"}}\n'
        raw.write_text(old)
        first = self.run_one()
        self.env.update(RESULT='{"server_info":{"quantization":"awq"}}\n', EXIT_CODE="7")
        second = self.run_one(code=7)
        self.assertNotEqual(first["run_id"], second["run_id"])
        for record in (first, second):
            self.assertEqual(record["reported_quantization"], "unknown")
            self.assertIsNone(record["completed"])
        self.assertEqual(raw.read_text(), old + self.env["RESULT"])

    def test_a7_batch_appends_multiple_rows(self):
        self.manifest["entries"] = [self.entries[1]]
        self.entries[1]["args"] += ["--result-filename", "batch.jsonl"]
        old = '{"run_name":"old"}\n'
        Path("batch.jsonl").write_text(old)
        self.env["RESULT"] = (json.dumps({"run_name": self.entries[1]["id"]}) + "\n") * 2
        (artifact,) = self.run_one()["artifacts"]
        self.assertEqual(artifact["start"], len(old))
        self.assertEqual(artifact["rows"], 2)

    def test_a7_traffic_append_uses_only_current_interval(self):
        raw = Path("server-traffic-random.jsonl")
        old = '{"server_info":{"quantization":"gptq"}}\n'
        raw.write_text(old)
        record = self.traffic_record(server_info={"quantization": "awq"})
        self.assertIsNone(record["completed"])
        self.assertEqual(record["reported_quantization"], "awq")
        self.assertEqual(record["artifacts"][0]["start"], len(old))
        self.assertEqual(record["artifacts"][0]["end"], raw.stat().st_size)
        self.assert_unknown(record, "effective_backend", "fallback")

    def test_a7_wrong_tag_or_rewritten_file(self):
        self.entries[4]["args"] += ["--tag", "mine"]
        row = {"tag": "other", "server_info": {"quantization": "awq"}}
        first = self.traffic_record(**row)
        row["tag"] = "mine"
        self.env["WRITE_MODE"] = "w"
        size = Path("server-traffic-random.jsonl").stat().st_size
        self.env["RESULT"] = " " * (size - 1) + "\n" + json.dumps(row) + "\n"
        self.assert_unknown(first, "reported_quantization")
        self.assert_unknown(self.run_one(), "reported_quantization")

    def test_a8_external_module_only(self):
        del self.env["SGLANG_MODEL_PATH"]
        self.manifest["entries"] = [
            {
                "id": "external",
                "module": "example.eval",
                "start_server": False,
                "args": ["--base-url", "http://127.0.0.1:30000/v1", "--out-dir", "eval"],
            }
        ]
        record = self.run_one("--model-profile", "awq")
        (call,) = Path("calls").read_text().splitlines()
        self.assertNotIn("--quantization", json.loads(call))
        self.assertEqual(record["endpoint"], "http://127.0.0.1:30000/v1")
        self.assertIn("metrics.json", json.dumps(record["artifacts"]))
        self.assertEqual(record["result_status"], "unverified")
        self.assertTrue(json.loads(Path("eval/metrics.json").read_text())["partial"])

        # Masking the output directory must not hide a positional workload name.
        self.manifest["entries"][0]["args"].append("gsm8k")
        first = self.run_one("--model-profile", "awq")
        self.manifest["entries"][0]["args"][-1] = "mmlu"
        second = self.run_one("--model-profile", "awq")
        self.assertNotEqual(first["plan_sha256"], second["plan_sha256"])


if __name__ == "__main__":
    unittest.main()
