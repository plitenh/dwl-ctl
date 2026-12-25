#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SGLANG_DIR="${1:-$ROOT/benchmarks/cases/sglang}"
PATCH_DIR="${2:-$ROOT/patches/sglang}"

cd "$SGLANG_DIR"

shopt -s nullglob
patches=("$PATCH_DIR"/*.patch)

if [[ ${#patches[@]} -eq 0 ]]; then
	echo "[dwl-ctl] no patches to apply"
	exit 0
fi

for patch in "${patches[@]}"; do
	echo "[dwl-ctl] applying $(basename "$patch")"
	git am --3way "$patch"
done

echo "[dwl-ctl] applied ${#patches[@]} patch(es)"
