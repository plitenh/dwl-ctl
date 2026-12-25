#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
CASES_DIR="$ROOT/benchmarks/cases"
OUTPUT_DIR="${SGLANG_BENCH_OUTPUT_DIR:-$ROOT/artifacts/benchmarks}"
RUNNER="$ROOT/benchmarks/scripts/run_case.py"
PYTHON="${SGLANG_PYTHON:-python3}"

shopt -s nullglob
if (($#)); then
	cases=("$@")
else
	cases=("$CASES_DIR"/*.json)
fi

if ((${#cases[@]} == 0)); then
	echo "no benchmark cases found" >&2
	exit 1
fi

for case in "${cases[@]}"; do
	cmd=("$PYTHON" "$RUNNER" --case "$case" --output-dir "$OUTPUT_DIR")
	if [[ "${SGLANG_START_SERVER:-0}" == "1" ]]; then
		cmd+=(--start-server)
	fi
	echo "[benchmark] ${case}"
	"${cmd[@]}"
done

"$PYTHON" "$ROOT/benchmarks/scripts/aggregate_results.py" --output-dir "$OUTPUT_DIR"
