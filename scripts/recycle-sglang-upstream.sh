#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
UPSTREAM_DIR="${SGLANG_UPSTREAM_DIR:-$ROOT/artifacts/sglang-upstream}"
SGLANG_RECYCLE_BUILD_CACHE="${SGLANG_RECYCLE_BUILD_CACHE:-0}"

rm -rf "$UPSTREAM_DIR"

if [[ "$SGLANG_RECYCLE_BUILD_CACHE" == "1" ]] && command -v uv >/dev/null 2>&1; then
	uv cache clean
fi

echo "[recycle] upstream SGLang source checkout removed: $UPSTREAM_DIR"
