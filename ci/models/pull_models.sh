#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
MODEL_NAME="${1:-}"

usage() {
	echo "usage: $0 {ocr|qwen4|daisy}" >&2
	exit 2
}

case "$MODEL_NAME" in
ocr)
	MODEL_REPO="${OCR_MODEL_REPO:-PaddlePaddle/PaddleOCR-VL-1.6}"
	MODEL_REVISION="${OCR_MODEL_REVISION:-59587041fd20a5b20cf22e5bf88db27dd0b544fc}"
	MODEL_DIR="${OCR_MODEL_DIR:-${DWL_CTL_MODEL_ROOT:-$ROOT/artifacts/models}/ocr}"
	;;
qwen4)
	MODEL_REPO="${QWEN4_MODEL_REPO:-Qwen/Qwen4-35B-A3B}"
	MODEL_REVISION="${QWEN4_MODEL_REVISION:-master}"
	MODEL_DIR="${QWEN4_MODEL_DIR:-${DWL_CTL_MODEL_ROOT:-$ROOT/artifacts/models}/qwen4}"
	;;
daisy)
	MODEL_REPO="${DAISY_MODEL_REPO:-RadixArk/DaisyRose-27B}"
	MODEL_REVISION="${DAISY_MODEL_REVISION:-master}"
	MODEL_DIR="${DAISY_MODEL_DIR:-${DWL_CTL_MODEL_ROOT:-$ROOT/artifacts/models}/daisy-rose}"
	;;
*)
	usage
	;;
esac

MODEL_ROOT="${DWL_CTL_MODEL_ROOT:-$ROOT/artifacts/models}"
MODELSCOPE_CACHE="${MODELSCOPE_CACHE:-$MODEL_ROOT/.cache/modelscope}"
PULL_MODE="${MODEL_PULL_MODE:-full}"
TOTAL_TIMEOUT="${MODEL_PULL_TOTAL_TIMEOUT:-0}"
UV_BIN="${UV_BIN:-uv}"
PYTHON_BIN="${PYTHON_BIN:-python3}"

mkdir -p "$MODEL_ROOT" "$MODEL_DIR" "$MODELSCOPE_CACHE"

if [[ -n "${MODELSCOPE_BIN:-}" ]]; then
	:
elif command -v modelscope >/dev/null 2>&1; then
	MODELSCOPE_BIN="$(command -v modelscope)"
else
	VENV="${MODEL_PULL_VENV:-$ROOT/.venv-models}"
	if [[ ! -x "$VENV/bin/modelscope" ]]; then
		"$UV_BIN" venv --clear --python "$PYTHON_BIN" "$VENV"
		"$UV_BIN" pip install --python "$VENV/bin/python" modelscope
	fi
	MODELSCOPE_BIN="$VENV/bin/modelscope"
fi

args=(
	download
	--repo-type model
	--revision "$MODEL_REVISION"
	--local-dir "$MODEL_DIR"
	--cache-dir "$MODELSCOPE_CACHE"
)

if [[ "$PULL_MODE" == "metadata" ]]; then
	args+=(
		--include
		'config.json'
		'configuration.json'
		'generation_config.json'
		'tokenizer*'
		'merges.txt'
		'vocab.json'
		'*.py'
	)
fi

if [[ "$TOTAL_TIMEOUT" != "0" ]]; then
	args+=(--total-timeout "$TOTAL_TIMEOUT")
fi

args+=("$MODEL_REPO")

echo "[models] name=$MODEL_NAME repo=$MODEL_REPO revision=$MODEL_REVISION"
echo "[models] dir=$MODEL_DIR cache=$MODELSCOPE_CACHE mode=$PULL_MODE"
"$MODELSCOPE_BIN" "${args[@]}"
test -f "$MODEL_DIR/config.json"
echo "[models] $MODEL_NAME ready: $MODEL_DIR"
