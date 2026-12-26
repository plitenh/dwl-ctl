#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SGLANG_DIR="$ROOT/benchmarks/cases/sglang"
PATCH_DIR="$ROOT/patches/sglang"

cd "$SGLANG_DIR"

if [[ -n "$(git status --porcelain)" ]]; then
	echo "[dwl-ctl] submodule has uncommitted changes; commit them first"
	exit 1
fi

count="$(git rev-list --count HEAD...origin/main 2>/dev/null || echo 0)"
if [[ "$count" == "0" ]]; then
	echo "[dwl-ctl] no commits ahead of origin/main to export"
	exit 0
fi

mkdir -p "$PATCH_DIR"
git format-patch -"$count" -o "$PATCH_DIR"

echo "[dwl-ctl] exported $count patch(es) to $PATCH_DIR"
