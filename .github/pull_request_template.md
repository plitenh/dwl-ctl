## Summary

<!-- Describe the problem, the intended result, and who or what is affected. -->

## Related issue

<!-- Link an issue, for example: Fixes #123. Write "N/A" if there is no related issue. -->

## Area of change

- [ ] SGLang deployment or serving
- [ ] `dwl-ctl` multimodal (MM) behavior
- [ ] `dwl-ctl` OCR behavior or model integration
- [ ] Serialized memory, persistence, or feedback
- [ ] SGLang strategy, model selection, or configuration
- [ ] SGLang performance or quality optimization
- [ ] Nix flake or development environment
- [ ] Docker image or container environment
- [ ] Linux support
- [ ] macOS or Windows support
- [ ] Python / uv tooling (legacy or deprecation work)
- [ ] CI, benchmarks, or evaluation
- [ ] Documentation
- [ ] Other (describe below)

## Design and behavior

<!--
Describe the affected logical component(s), their responsibilities, and the
interfaces or data contracts that change. Source directory and file names may
change; focus on behavior and boundaries.

For image/OCR changes, explain relevant input/output formats, serialization,
model endpoint, and error handling. For environment changes, list supported
platforms and any new runtime or build requirements.
-->

## Memory and learning behavior

<!-- Complete for memory, persistence, or feedback changes; otherwise write "N/A". -->

- Data stored and its purpose:
- Identity/keying, lifetime, and deletion behavior:
- Schema or migration compatibility:
- User feedback or correction flow:
- Can stored or learned results affect recognition automatically?:
- Privacy and security considerations:

## SGLang deployment or optimization

<!-- Complete when changing SGLang deployment, strategy, or performance; otherwise write "N/A". -->

- Model and serving configuration:
- Hardware and software environment:
- Cache, quantization, or precision changes:
- Expected impact and known limitations:

| Metric | Baseline | This change | Difference | Model / hardware / configuration |
|---|---:|---:|---:|---|
| <!-- e.g. latency, throughput, or task quality --> | | | | |

<!-- Link reproducible benchmark or accuracy results. Do not attach model weights or datasets. -->

## Compatibility and risk

- User-visible behavior, CLI, or output contract changes:
- Configuration, model, or runtime compatibility:
- Platform-specific impact:
- Dependencies, defaults, limitations, or rollback considerations:

## Verification

<!-- List exact commands and results. Include relevant platform, model, and hardware details. -->

| Command or scenario | Result (pass/fail/not run) | Notes |
|---|---|---|
| `nix flake check` | | |
| `nix build .#dwl-ctl` (if applicable) | | |
| `nix run .#dwl-ctl` (if applicable) | | |
| Docker build or runtime check (if applicable) | | |
| OCR, MM, memory, or model integration check | | |
| SGLang benchmark or quality evaluation (if applicable) | | |
| Platform-specific checks | | |
| Other relevant checks | | |

<!-- Summarize checks not run and why. Link CI runs, logs, benchmarks, and quality results. -->

## SGLang patch checklist

<!-- Complete when this PR changes SGLang source; otherwise write "N/A". -->

- [ ] SGLang changes are represented by ordered patch files under `patches/sglang/`.
- [ ] `patches/sglang/NOTES.md` records each patch's motivation, impact, and benchmark.
- [ ] The repository's SGLang submodule pointer remains on the upstream/base commit.
- [ ] `bash scripts/apply-patches.sh` passes.

## Documentation and artifacts

- Documentation updated to reflect changed behavior, interfaces, and supported environments:
- Benchmark, evaluation, or accuracy results:
- CI run(s):

## Repository protection checklist

- [ ] I have read [`PROTECT.md`](../PROTECT.md) and followed the applicable rules.
- [ ] No credentials, personal data, model weights, datasets, recordings, core dumps, profiler traces, or large build artifacts are included.
- [ ] Protected paths and generated files were handled according to `PROTECT.md`.
- [ ] Any third-party code preserves its license and copyright notices.
