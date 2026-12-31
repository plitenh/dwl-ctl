# Contributing to dwl-ctl

Repository settings: public, default branch `master`, fork enabled, Issues enabled, Wiki disabled, Projects enabled.

## Environment

```bash
git clone https://github.com/plitenh/dwl-ctl.git
cd dwl-ctl
git submodule update --init --recursive
nix develop
```

GitHub CLI users:

```bash
gh auth login
gh repo set-default plitenh/dwl-ctl
```

## Branches and commits

- Do not push directly to `master`.
- Branch names: `feat/<topic>`, `fix/<topic>`, `bench/<topic>`, `ci/<topic>`.
- One PR should change one concern.
- Use Conventional Commits, for example `feat:`, `fix:`, `bench:`, `ci:`.

## Code style

```bash
nix fmt
nix flake check --no-build --no-update-lock-file
lit -v ci/lit/suites/qor ci/lit/suites/signoff
```

Shell scripts must pass `shellcheck` and `shfmt -d`.

## SGLang patch flow

All SGLang changes enter as ordered patches under `patches/sglang/`.

```bash
cd benchmarks/cases/sglang
git switch -c dwl-ctl/<topic>
# change and test locally
git add -A
git commit
git format-patch -1 -o ../../patches/sglang
cd ../..
```

Then:

1. Update `patches/sglang/NOTES.md` with motivation, impact, and benchmark.
2. Commit only `patches/sglang/*.patch` and `NOTES.md`.
3. Do not commit the submodule at a patched commit.
4. When syncing upstream, reset the submodule to the upstream base before moving the main repo pointer.

Verify patches:

```bash
bash scripts/apply-patches.sh
```

## PR checks

Before opening a PR:

- CI is green.
- `PROTECT.md` red lines are satisfied.
- No credentials, personal data, model weights, datasets, or large build artifacts.
- SGLang changes are patch-only.

## Issues

Open an Issue for reproducible defects, performance observations, or build problems. Do not expose tokens, ADP IDs, or personal contact information.
