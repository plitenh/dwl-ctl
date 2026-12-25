#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
DOCKER="${DOCKER:-docker}"
GPU_BACKEND="${GPU_BACKEND:-cuda}"
GPU_ENABLED="${GPU_ENABLED:-1}"
GPU_ARCH="${GPU_ARCH:-}"
PYTORCH_ROCM_ARCH="${PYTORCH_ROCM_ARCH:-}"
UBUNTU_RUNTIME_IMAGE="${UBUNTU_RUNTIME_IMAGE:-ubuntu:22.04}"
DEMO="${DEMO:-0}"
SGLANG_PORT="${SGLANG_PORT:-30000}"
AGENT_PORT="${AGENT_PORT:-8080}"
CI_IMAGE="${CI_IMAGE:-dwl-ctl:ci-runtime}"
DEMO_IMAGE="${DEMO_IMAGE:-dwl-ctl:demo-desktop}"
SGLANG_IMAGE="${SGLANG_IMAGE:-docker.m.daocloud.io/lmsysorg/sglang:v0.5.20}"
SGLANG_RUNTIME_IMAGE="${SGLANG_RUNTIME_IMAGE:-dwl-ctl:sglang-runtime}"
SGLANG_SOURCE_LOCAL_IMAGE="${SGLANG_SOURCE_LOCAL_IMAGE:-dwl-ctl:sglang-source-local}"
SGLANG_SOURCE_UPSTREAM_IMAGE="${SGLANG_SOURCE_UPSTREAM_IMAGE:-dwl-ctl:sglang-source-upstream}"
SGLANG_REPO="${SGLANG_REPO:-https://github.com/plitenh/sglang.git}"
SGLANG_REF="${SGLANG_REF:-main}"
FLATPAK_STEAM_REF="${FLATPAK_STEAM_REF:-app/com.valvesoftware.Steam/x86_64/stable}"
FLATPAK_FEISHU_REF="${FLATPAK_FEISHU_REF:-}"

case "${GPU_BACKEND}" in
cuda)
	GPU_RUNTIME_IMAGE="${GPU_RUNTIME_IMAGE:-nvidia/cuda:12.6.3-devel-ubuntu22.04}"
	;;
rocm)
	GPU_RUNTIME_IMAGE="${GPU_RUNTIME_IMAGE:-rocm/sgl-dev:v0.5.20-rocm724-gfx1151-20260924}"
	;;
*)
	printf 'Unsupported GPU_BACKEND=%s (expected cuda or rocm)\n' "$GPU_BACKEND" >&2
	exit 1
	;;
esac

common_build_args=(
	--file "$ROOT/ci/docker/Dockerfile"
	--build-arg "GPU_BACKEND=$GPU_BACKEND"
	--build-arg "GPU_RUNTIME_IMAGE=$GPU_RUNTIME_IMAGE"
	--build-arg "GPU_ARCH=$GPU_ARCH"
	--build-arg "PYTORCH_ROCM_ARCH=$PYTORCH_ROCM_ARCH"
	--build-arg "UBUNTU_RUNTIME_IMAGE=$UBUNTU_RUNTIME_IMAGE"
	--build-arg "DEMO=$DEMO"
	--build-arg "SGLANG_IMAGE=$SGLANG_IMAGE"
	--build-arg "SGLANG_REPO=$SGLANG_REPO"
	--build-arg "SGLANG_REF=$SGLANG_REF"
	--build-arg "FLATPAK_STEAM_REF=$FLATPAK_STEAM_REF"
	--build-arg "FLATPAK_FEISHU_REF=$FLATPAK_FEISHU_REF"
)

build_ci() {
	"$DOCKER" build \
		"${common_build_args[@]}" \
		--target ci-runtime \
		--tag "$CI_IMAGE" \
		"$ROOT"
}

build_demo() {
	"$DOCKER" build \
		"${common_build_args[@]}" \
		--build-arg "DEMO=1" \
		--target demo-desktop \
		--tag "$DEMO_IMAGE" \
		"$ROOT"
}

build_sglang() {
	"$DOCKER" build \
		--file "$ROOT/ci/docker/Dockerfile" \
		--build-arg "SGLANG_IMAGE=$SGLANG_IMAGE" \
		--target sglang-runtime \
		--tag "$SGLANG_RUNTIME_IMAGE" \
		"$ROOT"
}

build_sglang_local() {
	if [[ ! -e "$ROOT/benchmarks/cases/sglang/.git" ]]; then
		echo "[build] sglang-source-local requires an initialized local submodule and a build context that contains its gitdir" >&2
		echo "[build] CI must use sglang-source-upstream instead" >&2
		exit 1
	fi
	"$DOCKER" build \
		--file "$ROOT/ci/docker/Dockerfile" \
		--build-arg "GPU_BACKEND=$GPU_BACKEND" \
		--build-arg "GPU_RUNTIME_IMAGE=$GPU_RUNTIME_IMAGE" \
		--build-arg "GPU_ARCH=$GPU_ARCH" \
		--build-arg "PYTORCH_ROCM_ARCH=$PYTORCH_ROCM_ARCH" \
		--target sglang-source-local \
		--tag "$SGLANG_SOURCE_LOCAL_IMAGE" \
		"$ROOT"
}

build_sglang_upstream() {
	"$DOCKER" build \
		--file "$ROOT/ci/docker/Dockerfile" \
		--build-arg "GPU_BACKEND=$GPU_BACKEND" \
		--build-arg "GPU_RUNTIME_IMAGE=$GPU_RUNTIME_IMAGE" \
		--build-arg "GPU_ARCH=$GPU_ARCH" \
		--build-arg "PYTORCH_ROCM_ARCH=$PYTORCH_ROCM_ARCH" \
		--build-arg "SGLANG_REPO=$SGLANG_REPO" \
		--build-arg "SGLANG_REF=$SGLANG_REF" \
		--target sglang-source-upstream \
		--tag "$SGLANG_SOURCE_UPSTREAM_IMAGE" \
		"$ROOT"
}

gpu_run_flags=()
if [[ "$GPU_ENABLED" == "1" ]]; then
	case "$GPU_BACKEND" in
	cuda)
		gpu_run_flags+=(--gpus all)
		;;
	rocm)
		gpu_run_flags+=(--device /dev/kfd --device /dev/dri --group-add video --group-add render)
		;;
	esac
fi

port_flags=(
	-p "127.0.0.1:${SGLANG_PORT}:30000"
	-p "127.0.0.1:${AGENT_PORT}:8080"
)

run_ci() {
	"$DOCKER" run --rm -i \
		--ipc host \
		--shm-size 16g \
		"${port_flags[@]}" \
		"$CI_IMAGE" "$@"
}

run_demo() {
	"$DOCKER" run --rm -i \
		--privileged \
		--ipc host \
		--shm-size 16g \
		"${port_flags[@]}" \
		"$DEMO_IMAGE" "$@"
}

run_sglang() {
	"$DOCKER" run --rm -i \
		"${gpu_run_flags[@]}" \
		--ipc host \
		--shm-size 16g \
		"${port_flags[@]}" \
		"$SGLANG_RUNTIME_IMAGE" "$@"
}

usage() {
	cat <<'EOF'
Usage: ci/docker/build.sh {ci-runtime|demo-desktop|sglang-runtime|sglang-source-local|sglang-source-upstream|run-ci|run-demo|run-sglang}

Environment:
  GPU_BACKEND            cuda|rocm (default: cuda)
  GPU_ENABLED            1 to attach GPU devices (default: 1)
  GPU_RUNTIME_IMAGE      override GPU base image
  UBUNTU_RUNTIME_IMAGE   non-GPU base image (default: ubuntu:22.04)
  GPU_ARCH               CUDA arch or AMD GPU arch
  PYTORCH_ROCM_ARCH      AMD PyTorch ROCm arch list
  DEMO                   1 only for demo-desktop (default: 0)
  SGLANG_IMAGE           prebuilt SGLang base image
  SGLANG_REPO            upstream SGLang git URL
  SGLANG_REF             upstream SGLang branch/tag
  FLATPAK_STEAM_REF      pinned Flathub Steam ref (empty to skip)
  FLATPAK_FEISHU_REF     pinned Flathub Feishu ref (empty to skip)
  SGLANG_PORT            host port for container 30000 (default: 30000)
  AGENT_PORT             host port for container 8080 (default: 8080)
EOF
}

case "${1:-}" in
ci-runtime) build_ci ;;
demo-desktop) build_demo ;;
sglang-runtime) build_sglang ;;
sglang-source-local) build_sglang_local ;;
sglang-source-upstream) build_sglang_upstream ;;
run-ci)
	shift
	run_ci "$@"
	;;
run-demo)
	shift
	run_demo "$@"
	;;
run-sglang)
	shift
	run_sglang "$@"
	;;
help | --help | -h) usage ;;
*)
	usage; exit 1
	;;
esac
