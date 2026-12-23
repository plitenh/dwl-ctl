#!/usr/bin/env bash
set -euo pipefail

DOCKER="${DOCKER:-docker}"
SGLANG_SOURCE_IMAGE="${SGLANG_SOURCE_IMAGE:-dwl-ctl:sglang-source-upstream}"

"$DOCKER" image rm -f "$SGLANG_SOURCE_IMAGE" >/dev/null 2>&1 || true

if [[ "${SGLANG_RECYCLE_BUILD_CACHE:-0}" == "1" ]]; then
	"$DOCKER" builder prune --force
fi

echo "[recycle] upstream SGLang image and selected build cache released"
