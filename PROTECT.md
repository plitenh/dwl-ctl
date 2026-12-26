# PROTECT.md

These are the merge red lines for `dwl-ctl`.

## Repository protection

- Public repository, default branch `main`, fork enabled, Issues enabled, Wiki disabled, Projects enabled.
- `main` requires PR review before merge.
- Force push and branch deletion are forbidden.
- Prefer squash or rebase merges to keep history linear.
- Signed commits are recommended.

## Protected paths

| Path | Rule |
|---|---|
| `benchmarks/cases/sglang/` | SGLang submodule; do not modify the worktree in the main repo or point it at a patched commit |
| `patches/sglang/` | Only ordered `.patch` files and `NOTES.md`; do not delete historical patches without review |
| `flake.nix` / `flake.lock` | `flake.lock` is generated; do not edit by hand |
| `.github/workflows/` | CI changes must document impact |
| `ci/docker/` | Image tags, GPU bases, and demo dependency changes require explicit review |
| `ci/benchmarks/` / `ci/eval/` / `ci/vision/` | Thresholds and signoff gates are protected |

## Sensitive information

Do not commit tokens, ADP IDs, passwords, API keys, private keys, certificates, personal emails, phone numbers, or names. Use placeholder values in `.env.example` only.

## Large files and model artifacts

Do not commit model weights, LoRA or quantized weights, datasets, screenshots, recordings, core dumps, profiler traces, or large logs. Results belong in `benchmarks/baselines/` and must follow `.gitignore`.

## Submodule and patch red lines

- SGLang optimizations must be represented by `patches/sglang/`.
- The main repo submodule pointer must stay on the upstream/base commit.
- Every patch must record motivation, impact, and benchmark in `patches/sglang/NOTES.md`.

## License

- `benchmarks/cases/sglang` is Apache-2.0; preserve its license and copyright notices.
- `dwl-ctl` has not selected a final license. Do not add third-party code that conflicts with a future release.

## Quality gates

Merges require:

- `nix flake check` passes.
- Nix files pass `nix fmt -- --check .`.
- Shell scripts pass `shellcheck` and `shfmt -d`.
- Lit QoR/signoff suites pass.
- SGLang patches include benchmark or accuracy comparison.

## Incident handling

If credentials or personal data are committed:

1. Revoke or rotate the credential immediately.
2. Mark the issue as a security incident.
3. Rewrite history or contact the owner; do not only delete in a later commit.
