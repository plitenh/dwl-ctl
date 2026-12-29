#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SGLANG_DIR="${1:-$ROOT/benchmarks/cases/sglang}"
PATCH_DIR="${2:-$ROOT/patches/sglang}"
LOCK_DIR="${DWL_CTL_LOCK_DIR:-$ROOT/artifacts/locks}"
LOCK_FILE="$LOCK_DIR/sglang-module-chain.lock"

cd "$SGLANG_DIR"

shopt -s nullglob
patches=("$PATCH_DIR"/*.patch)

if [[ ${#patches[@]} -eq 0 ]]; then
	echo "[dwl-ctl] no patches to apply"
	exit 0
fi

if command -v flock >/dev/null 2>&1; then
	mkdir -p "$LOCK_DIR"
	exec 9>"$LOCK_FILE"
	flock 9
	trap 'flock -u 9' EXIT
	echo "[dwl-ctl] locked SGLang module and patch chain: $LOCK_FILE"
else
	echo "[dwl-ctl] flock unavailable; applying patches without a lock" >&2
fi

for patch in "${patches[@]}"; do
	echo "[dwl-ctl] applying $(basename "$patch")"
	git am --3way "$patch"
done

echo "[dwl-ctl] applied ${#patches[@]} patch(es)"
