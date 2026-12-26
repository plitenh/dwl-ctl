#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

echo "[dwl-ctl] submodule status:"
git -C "$ROOT" submodule status --recursive

echo "[dwl-ctl] repo checks:"
git -C "$ROOT/benchmarks/cases/sglang" rev-parse --git-dir >/dev/null 2>&1
test -d "$ROOT/patches/sglang"
test -f "$ROOT/ci/docker/Dockerfile"
test -f "$ROOT/ci/docker/build.sh"
test -f "$ROOT/ci/docker/configuration.nix"
test -f "$ROOT/flake.nix"

echo "[dwl-ctl] ready"
