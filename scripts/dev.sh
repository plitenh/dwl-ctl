#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

echo "[dwl-ctl] submodule status:"
git -C "$ROOT" submodule status --recursive

echo "[dwl-ctl] repo checks:"
test -d "$ROOT/third_party/sglang/.git"
test -d "$ROOT/patches/sglang"
test -f "$ROOT/docker/Dockerfile.dev"
test -f "$ROOT/docker/Dockerfile.rocm"
test -f "$ROOT/flake.nix"

echo "[dwl-ctl] ready"
