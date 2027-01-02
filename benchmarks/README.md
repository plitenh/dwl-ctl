# Benchmark workspace

The benchmark workspace has three layers:

- `cases/sglang/` is the SGLang source submodule and its upstream serving
  benchmarks.
- `upstream/` pins external desktop, system, and agent evaluation projects.
- `src/` contains `dwl-ctl`-specific benchmarks grouped by source area.
  `src/rsi/` compares successive evaluation reports.

Initialize only the benchmark sources you need:

```bash
git submodule update --init --depth 1 benchmarks/upstream/desktop/osworld
git submodule update --init --depth 1 benchmarks/upstream/desktop/workarena
git submodule update --init --depth 1 benchmarks/upstream/system/sysbench
git submodule update --init --depth 1 benchmarks/upstream/system/fio
git submodule update --init --depth 1 benchmarks/upstream/system/iperf3
git submodule update --init --depth 1 benchmarks/upstream/agents/swe-bench
git submodule update --init --depth 1 benchmarks/upstream/agents/agentbench
```

The submodule commits in the parent repository pin the evaluated source
versions. Dataset downloads and each upstream project's runtime setup are
separate steps. Refer to [`src/README.md`](src/README.md) for the source coverage
matrix and local commands.

For reproducible comparisons, archive the benchmark JSON together with the
`dwl-ctl` commit, submodule revisions, model revisions, prompts/configuration,
and host environment. Keep desktop automation inside a disposable VM and run
system baselines separately from application measurements.

## Compare checkpoints on the same workloads

Changing only `server.args` to AWQ left four batch commands on GPTQ. The old
preview hid all four server launches, so both runs looked identical ([#16](https://github.com/plitenh/ctl/issues/16)).
Use `--model-profile` to select quantization once for the same eight workloads.
Without a profile, each v1 entry keeps its own settings, including the bundled GPTQ defaults.

### Check the plan without a GPU

From the repository root with Python 3.12, add a profile to a temporary copy.
The example ID and revision are placeholders.

```bash
work=$(mktemp -d)
python3 - "$work/profiles.json" <<'PY'
import json, sys
from pathlib import Path

data = json.loads(Path("benchmarks/upstream_benchmarks.json").read_text())
data["model_profiles"] = {
    "candidate": {"model": "example/checkpoint", "revision": "example", "requested_quantization": "awq"}
}
Path(sys.argv[1]).write_text(json.dumps(data))
PY
SGLANG_START_SERVER=1 python3 benchmarks/scripts/run_upstream.py \
  --manifest "$work/profiles.json" --model-profile candidate
python3 -B ci/validation/test_benchmark_profiles.py -v
```

Expect 12 commands. Four batch modules and four server launches request AWQ
exactly once. The four traffic clients receive no quantization flag. Set
`SGLANG_START_SERVER=0` to preview eight modules with no managed launches.
`--validate-only` checks the plan. Only `--run` executes it. The shell wrapper
`run_bench.sh` adds `--run` automatically.

For a real run, declare the model and revision, set `SGLANG_MODEL_PATH` to
matching local weights and `SGLANG_PYTHON` to the benchmark interpreter.
Profiles accept `gptq` or `awq`. They neither download nor verify weights.

- Batch modules manage their own workers. With an explicit `--base-url` and
  profile, `server_batch` drops local model and quantization flags. It may also
  reuse a running server. A requested profile cannot reconfigure that server.
- Managed entries need `start_server: true` and `SGLANG_START_SERVER=1`. Use
  the exact health-check root `http://127.0.0.1:<server.port>` as in the
  bundled manifest. Implicit ports, localhost, IPv6 and URL paths are rejected.
- External clients can use `start_server: false` and their own endpoint, including
  `/v1`. The runner can reference `--output-file` or `metrics.json` under
  `--out-dir` without interpreting scores.

### Compare run records

Keep a separate working directory and `--output-dir` per run. Batch modules
default to appending to `./result.jsonl`. Use one writer per result file.
Archive the manifest and raw outputs alongside `metadata/<run_id>.jsonl`.
Each attempted entry produces one record.

| Field | What it tells you |
| --- | --- |
| `manifest_sha256` | Fingerprint of the whole parsed manifest with sorted object keys, before environment expansion. |
| `plan_sha256` | Fingerprint of this entry's mode and resolved argument lists, including interpreter and model paths. Masks common credentials, URL queries and output destinations. It cannot verify weight contents. |
| `requested_quantization`, `launch_quantization` | Experiment intent and the flag passed to a model loader. The latter is null for clients of existing services. |
| `reported_quantization`, `configuration_match` | Compare the current traffic row's reported setting with the request. An AWQ request and GPTQ report mean a mismatch. They do not prove fallback. |
| `effective_backend`, `fallback` | Only attributable Marlin selection and layer fallback messages at `ee2f7f1` are recognized. Expect `unknown` for ordinary GPTQ/AWQ without direct evidence. No GPU trace is collected. |
| `completed`, `result_status` | Observed successful requests from a matching traffic row, or null. Successful execution leaves completeness `unverified`. Failures are `incomplete`. |

Check `status` and `exit_code` first. Early server exits have a separate
`server_exit_code`. Accepted JSONL rows carry byte offsets `[start, end)`.
Keep credentials out of manifests and arguments. Child processes can print
raw arguments even when the runner masks its own preview.
