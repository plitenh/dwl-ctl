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
