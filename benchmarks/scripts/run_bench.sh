#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
PYTHON="${SGLANG_PYTHON:-python3}"

"$PYTHON" "$ROOT/benchmarks/scripts/run_upstream.py" --run "$@"
