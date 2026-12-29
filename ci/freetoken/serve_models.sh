#!/usr/bin/env bash
set -euo pipefail

PYTHON="${FREETOKEN_PYTHON:-python3}"
FREETOKEN_BIN="${FREETOKEN_BIN:-ft}"
FREETOKEN_MODEL_ROOT="${FREETOKEN_MODEL_ROOT:-/tmp/dwl-ctl/models}"
FREETOKEN_CACHE_ROOT="${FREETOKEN_CACHE_ROOT:-${FREETOKEN_MODEL_ROOT}/.cache}"
QWEN_MODEL="${QWEN_MODEL:-${FREETOKEN_MODEL_ROOT}/qwen4}"
DAISY_MODEL="${DAISY_MODEL:-${FREETOKEN_MODEL_ROOT}/daisy-rose}"
HOST="${FREETOKEN_HOST:-0.0.0.0}"
QWEN_PORT="${QWEN_PORT:-1919}"
DAISY_PORT="${DAISY_PORT:-1920}"
QWEN_ARGS="${FREETOKEN_QWEN_ARGS:-}"
DAISY_ARGS="${FREETOKEN_DAISY_ARGS:-}"

export HF_HOME="${HF_HOME:-${FREETOKEN_CACHE_ROOT}/huggingface}"
export HUGGINGFACE_HUB_CACHE="${HUGGINGFACE_HUB_CACHE:-${HF_HOME}/hub}"
export TRITON_CACHE_DIR="${TRITON_CACHE_DIR:-${FREETOKEN_CACHE_ROOT}/triton}"
mkdir -p "$HF_HOME" "$HUGGINGFACE_HUB_CACHE" "$TRITON_CACHE_DIR"

if [[ -n "${FREETOKEN_ROCM_ARCH:-}" ]]; then
	export FREETOKEN_ROCM_ARCH
fi
if [[ -n "${PYTORCH_ROCM_ARCH:-}" ]]; then
	export PYTORCH_ROCM_ARCH
fi

wait_ready() {
	local port="$1"
	"$PYTHON" - "$HOST" "$port" <<'PY'
import sys
import urllib.request

host, port = sys.argv[1], sys.argv[2]
url = f"http://{host}:{port}/v1/models"
try:
    with urllib.request.urlopen(url, timeout=2) as response:
        sys.exit(0 if 200 <= response.status < 300 else 1)
except Exception:
    sys.exit(1)
PY
}

start_model() {
	local name="$1"
	local model="$2"
	local port="$3"
	local extra_args="$4"

	echo "[freetoken] starting ${name}: model=${model} port=${port}"
	# shellcheck disable=SC2086
	"$FREETOKEN_BIN" serve \
		--model "$model" \
		--host "$HOST" \
		--port "$port" \
		$extra_args &
	eval "${name}_PID=$!"
}

cleanup() {
	for name in QWEN DAISY; do
		local pid_var="${name}_PID"
		local pid="${!pid_var:-}"
		if [[ -n "$pid" ]]; then
			kill "$pid" >/dev/null 2>&1 || true
			wait "$pid" >/dev/null 2>&1 || true
		fi
	done
}
trap cleanup EXIT

start_model QWEN "$QWEN_MODEL" "$QWEN_PORT" "$QWEN_ARGS"
start_model DAISY "$DAISY_MODEL" "$DAISY_PORT" "$DAISY_ARGS"

wait_for_model() {
	local name="$1"
	local port="$2"

	echo "[freetoken] waiting for ${name} on port ${port}"
	for _ in $(seq 1 900); do
		if wait_ready "$port"; then
			return 0
		fi
		sleep 1
	done
	wait_ready "$port"
}

wait_for_model "Qwen" "$QWEN_PORT"
wait_for_model "DaisyRose" "$DAISY_PORT"

echo "[freetoken] both models are ready"
echo "[freetoken] Qwen:       http://${HOST}:${QWEN_PORT}/v1"
echo "[freetoken] DaisyRose:  http://${HOST}:${DAISY_PORT}/v1"
wait
