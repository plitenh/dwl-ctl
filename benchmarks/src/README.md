# Source benchmarks

This directory benchmarks the native tools under `src/`. Upstream suites are
pinned as submodules under `benchmarks/upstream/`; their datasets, browsers,
VMs, model weights, and container services are not downloaded by submodule
checkout.

## Coverage

| Source area | Benchmark | Primary measures | Environment |
| --- | --- | --- | --- |
| `recognition/vision` | `vision/run_pixel_form.py` on the checked-in recognition images | p50/p95 serialization latency, images/s | Local build; no model or desktop |
| `capture` | OSWorld/WorkArena task adapter | capture success, task success, end-to-end time | Disposable Wayland desktop |
| `input` | OSWorld/WorkArena task adapter | action success, action latency, task success | Disposable VM with `/dev/uinput` |
| `recognition/ocr` | `ci/recognition/evaluate.py` | text accuracy, element F1, request result | OCR model endpoint |
| `recognition/mm` | repeated OCR cases with memory on/off | cache hit rate, cold/warm latency, output equivalence | OCR endpoint and isolated memory directory |
| `recognition/decision` | `ci/recognition/evaluate.py` | decision accuracy and valid-plan rate | Text model endpoint |
| composed agent loop | OSWorld/WorkArena and AgentBench adapters | task completion, tool errors, steps, elapsed time | Isolated desktop and configured agent |
| iterative changes | `rsi/compare_iterations.py` | score delta and regressions on fixed cases | Baseline and candidate reports |

`sysbench`, `fio`, and `iperf3` measure host CPU, storage, and network
conditions. They are environment baselines, not direct measurements of
`dwl-ctl`; record their results alongside application runs when comparing
machines or revisions.

## Run the local vision microbenchmark

Build the package first, then run:

```bash
python3 benchmarks/src/vision/run_pixel_form.py \
  --binary ./result/bin/dwl-pixel-form \
  --repeats 20 \
  --report artifacts/benchmarks/pixel-form.json
```

The runner uses the checked-in PNG fixtures under `ci/recognition/cases/`,
performs one warm-up per image, validates each JSON output, and records raw
samples plus p50/p95 latency and throughput. It does not capture the desktop
or send input events.

## External suites

| Suite | Submodule | Role in `dwl-ctl` evaluation |
| --- | --- | --- |
| OSWorld | `upstream/desktop/osworld` | Desktop task definitions and success scoring |
| WorkArena | `upstream/desktop/workarena` | Browser and enterprise-workflow task coverage |
| sysbench | `upstream/system/sysbench` | CPU and scheduler baseline |
| fio | `upstream/system/fio` | Storage baseline |
| iperf3 | `upstream/system/iperf3` | Network baseline for model/API calls |
| SWE-bench | `upstream/agents/swe-bench` | Repository-level tool-use and multi-step task evaluation |
| AgentBench | `upstream/agents/agentbench` | General agent tool-use task definitions |

These are source checkouts only. Run each upstream suite using its own
environment and licensing requirements. Desktop suites must use a disposable
VM; do not point them at a personal desktop or production account. The
`dwl-input` task adapter must be explicitly enabled by that VM's runner.

## RSI evaluation protocol

For each agent/code iteration, run the same pinned fixture set and configuration
against both the baseline and candidate revision. Keep a held-out task split
out of the agent's prompt and tuning loop. Store the JSON reports with the
revision, model IDs, prompt/config hashes, and environment baseline. Compare
reports with:

```bash
python3 benchmarks/src/rsi/compare_iterations.py \
  artifacts/benchmarks/baseline.json \
  artifacts/benchmarks/candidate.json
```

An iteration counts as an improvement only when the overall score increases
and no reported component or case regresses beyond the configured tolerance.
Report task success, tool errors, number of steps, and elapsed time alongside
the recognition score; a higher score obtained by using more actions or much
more time is not automatically a better result.
