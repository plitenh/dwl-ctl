#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
PYTHON="${PYTHON:-python3}"
SGLANG_HOST="${SGLANG_HOST:-127.0.0.1}"
SGLANG_PORT="${SGLANG_PORT:-30000}"
SGLANG_MODEL="${SGLANG_MODEL:-PaddlePaddle/PaddleOCR-VL-1.6}"
MODEL_DIR="${MODEL_DIR:-/workspace/models/ocr}"
MODEL_REVISION="${MODEL_REVISION:-master}"
OCR_IMAGE_URL="${OCR_IMAGE_URL:-https://resources.modelscope.cn/race/image/7a76610c-befe-4f56-8e6a-5f00ed57a0c6.png}"
OUTPUT="${OUTPUT:-/workspace/outputs/ocr_colors.json}"
SGLANG_EXTRA_ARGS="${SGLANG_EXTRA_ARGS:-}"

if [[ ! -d "${MODEL_DIR}/.msc" && ! -d "${MODEL_DIR}/.git" && ! -f "${MODEL_DIR}/config.json" ]]; then
	echo "[sglang] downloading model ${SGLANG_MODEL} to ${MODEL_DIR}"
	mkdir -p "$(dirname "$MODEL_DIR")"
	"$PYTHON" -m modelscope download \
		--model "$SGLANG_MODEL" \
		--revision "$MODEL_REVISION" \
		--local_dir "$MODEL_DIR"
fi

echo "[sglang] launching server: model=${SGLANG_MODEL} port=${SGLANG_PORT}"
# shellcheck disable=SC2086
"$PYTHON" -m sglang.launch_server \
	--model-path "$MODEL_DIR" \
	--served-model-name "$(basename "$SGLANG_MODEL")" \
	--host 0.0.0.0 \
	--port "$SGLANG_PORT" \
	--trust-remote-code \
	--context-length 8192 \
	$SGLANG_EXTRA_ARGS &
SERVER_PID=$!
cleanup() {
	kill "$SERVER_PID" >/dev/null 2>&1 || true
	wait "$SERVER_PID" >/dev/null 2>&1 || true
}
trap cleanup EXIT

health_ok() {
	"$PYTHON" - "$SGLANG_HOST" "$SGLANG_PORT" <<'PY'
import sys
import urllib.request

host, port = sys.argv[1], sys.argv[2]
url = f"http://{host}:{port}/health"
try:
    with urllib.request.urlopen(url, timeout=2) as response:
        sys.exit(0 if 200 <= response.status < 300 else 1)
except Exception:
    sys.exit(1)
PY
}

echo "[sglang] waiting for health endpoint"
for _ in $(seq 1 600); do
	if health_ok; then
		break
	fi
	if ! kill -0 "$SERVER_PID" >/dev/null 2>&1; then
		echo "[sglang] server exited before becoming healthy" >&2
		exit 1
	fi
	sleep 1
done

health_ok

echo "[sglang] running OCR color serialization"
"$PYTHON" "$ROOT/ci/sglang/run_ocr_color.py" \
	--base-url "http://${SGLANG_HOST}:${SGLANG_PORT}/v1" \
	--model "$(basename "$SGLANG_MODEL")" \
	--image-url "$OCR_IMAGE_URL" \
	--output "$OUTPUT"

test -s "$OUTPUT"
echo "[sglang] output written to ${OUTPUT}"
