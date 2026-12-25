ARG NIX_BASE_IMAGE=nixos/nix:2.24.11
ARG UBUNTU_RUNTIME_IMAGE=ubuntu:22.04
ARG CUDA_RUNTIME_IMAGE=nvidia/cuda:12.6.3-devel-ubuntu22.04
ARG ROCM_RUNTIME_IMAGE=rocm/sgl-dev:v0.5.20-rocm724-gfx1151-20260924
ARG SGLANG_IMAGE=docker.m.daocloud.io/lmsysorg/sglang:v0.5.20
ARG SGLANG_REPO=https://github.com/plitenh/sglang.git
ARG SGLANG_REF=main
ARG GPU_BACKEND=cuda
ARG GPU_RUNTIME_IMAGE=${CUDA_RUNTIME_IMAGE}
ARG GPU_ARCH=
ARG PYTORCH_ROCM_ARCH=
ARG DEMO=0
ARG FLATPAK_STEAM_REF=app/com.valvesoftware.Steam/x86_64/stable
ARG FLATPAK_FEISHU_REF=

FROM ${NIX_BASE_IMAGE} AS nix-base
ENV NIX_CONFIG="experimental-features = nix-command flakes"
RUN mkdir -p /workspace && nix --version

FROM ${GPU_RUNTIME_IMAGE} AS gpu-runtime
ARG GPU_BACKEND
ARG GPU_ARCH
ARG PYTORCH_ROCM_ARCH
ENV GPU_BACKEND=${GPU_BACKEND} \
    GPU_ARCH=${GPU_ARCH} \
    PYTORCH_ROCM_ARCH=${PYTORCH_ROCM_ARCH}
RUN set -eu; \
    case "${GPU_BACKEND}" in \
      cuda) echo "GPU backend: cuda";; \
      rocm) echo "GPU backend: rocm";; \
      *) echo "Unsupported GPU_BACKEND=${GPU_BACKEND}" >&2; exit 1;; \
    esac

FROM ${UBUNTU_RUNTIME_IMAGE} AS ocr-client-build
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        cmake \
        build-essential \
        libcurl4-openssl-dev \
        libjson-c-dev \
        libpng-dev \
        libsqlite3-dev \
        libssl-dev \
        pkg-config \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /workspace
COPY src /workspace/src
RUN cmake -S /workspace/src -B /workspace/build -DCMAKE_BUILD_TYPE=Release \
    && cmake --build /workspace/build --parallel \
    && cmake --install /workspace/build

FROM ${UBUNTU_RUNTIME_IMAGE} AS ci-runtime
ARG DEMO
ENV DEBIAN_FRONTEND=noninteractive \
    PYTHONUNBUFFERED=1
RUN apt-get update && apt-get install -y --no-install-recommends \
        bash \
        ca-certificates \
        curl \
        git \
        jq \
        make \
        passwd \
        procps \
        ripgrep \
    && rm -rf /var/lib/apt/lists/*
COPY --from=nix-base /nix /nix
RUN set -eu; \
    groupadd --system nixbld; \
    for n in $(seq 1 32); do \
        useradd --system --no-create-home --shell /bin/bash \
            --gid nixbld --groups nixbld "nixbld${n}"; \
    done; \
    getent group nixbld; \
    getent passwd nixbld1
ENV PATH=/nix/var/nix/profiles/default/bin:/nix/var/nix/profiles/default/sbin:${PATH}
RUN nix --version
WORKDIR /workspace
COPY . .
RUN if [ "${DEMO}" = "1" ]; then \
        echo "ci-runtime: DEMO=1; desktop layer will be installed in demo-desktop"; \
    else \
        echo "ci-runtime: DEMO=0; skipping desktop dependencies"; \
    fi
EXPOSE 30000 8080
CMD ["sleep", "infinity"]

# Local-only convenience stage. A normal CI checkout cannot build this target:
# Docker excludes the submodule gitfile and the referenced .git/modules object DB
# from the build context. CI must use sglang-source-upstream instead.
FROM gpu-runtime AS sglang-source-local
ARG GPU_BACKEND
ENV DEBIAN_FRONTEND=noninteractive
WORKDIR /workspace
COPY benchmarks/cases/sglang benchmarks/cases/sglang
COPY patches/sglang patches/sglang
COPY scripts scripts
RUN if [ ! -e benchmarks/cases/sglang/.git ]; then \
        echo "benchmarks/cases/sglang submodule gitfile is not present in the Docker build context" >&2; \
        echo "sglang-source-local is local-only; CI must use sglang-source-upstream" >&2; \
        exit 1; \
    fi
RUN git -C benchmarks/cases/sglang rev-parse --is-inside-work-tree >/dev/null 2>&1 || { \
        echo "benchmarks/cases/sglang is not a usable git worktree in this image" >&2; \
        exit 1; \
    }
RUN bash scripts/apply-patches.sh /workspace/benchmarks/cases/sglang /workspace/patches/sglang
RUN cd benchmarks/cases/sglang/python && python3 -m pip install --no-cache-dir -e ".[all]"
EXPOSE 30000 8080
CMD ["sleep", "infinity"]

FROM gpu-runtime AS sglang-source-upstream
ARG GPU_BACKEND
ARG SGLANG_REPO
ARG SGLANG_REF
ENV DEBIAN_FRONTEND=noninteractive \
    GIT_AUTHOR_NAME=dwl-ctl \
    GIT_AUTHOR_EMAIL=dwl-ctl@localhost \
    GIT_COMMITTER_NAME=dwl-ctl \
    GIT_COMMITTER_EMAIL=dwl-ctl@localhost
WORKDIR /workspace
RUN git clone --depth 1 --branch "${SGLANG_REF}" "${SGLANG_REPO}" benchmarks/cases/sglang
COPY patches/sglang patches/sglang
COPY scripts scripts
RUN bash scripts/apply-patches.sh /workspace/benchmarks/cases/sglang /workspace/patches/sglang
RUN cd benchmarks/cases/sglang/python && python3 -m pip install --no-cache-dir -e ".[all]"
EXPOSE 30000 8080
CMD ["sleep", "infinity"]

FROM ${SGLANG_IMAGE} AS sglang-runtime
ENV PYTHONUNBUFFERED=1
RUN apt-get update && apt-get install -y --no-install-recommends \
        libcurl4 \
        libjson-c5 \
        libsqlite3-0 \
        libssl3 \
    && rm -rf /var/lib/apt/lists/*
COPY --from=ocr-client-build /usr/local/bin/dwl-ctl /usr/local/bin/dwl-ctl
RUN if command -v uv >/dev/null 2>&1; then \
        uv pip install --python "$(command -v python3)" --no-cache modelscope; \
    else \
        python3 -m ensurepip --upgrade; \
        python3 -m pip install --no-cache-dir modelscope; \
    fi
WORKDIR /workspace
COPY ci/sglang /workspace/ci/sglang
EXPOSE 30000 8080
CMD ["sleep", "infinity"]

FROM ci-runtime AS demo-desktop
ARG DEMO
ARG FLATPAK_STEAM_REF
ARG FLATPAK_FEISHU_REF
RUN set -eu; \
    if [ "${DEMO}" = "1" ]; then \
        echo "demo-desktop: installing Flatpak and session tools"; \
        apt-get update && apt-get install -y --no-install-recommends \
            dbus \
            flatpak \
            fuse3 \
            xdg-utils; \
        rm -rf /var/lib/apt/lists/*; \
        flatpak remote-add --if-not-exists flathub https://flathub.org/repo/flathub.flatpakrepo; \
        if [ -n "${FLATPAK_STEAM_REF}" ]; then \
            flatpak install -y flathub "${FLATPAK_STEAM_REF}"; \
        else \
            echo "demo-desktop: FLATPAK_STEAM_REF is empty; skipping Steam"; \
        fi; \
        if [ -n "${FLATPAK_FEISHU_REF}" ]; then \
            flatpak install -y flathub "${FLATPAK_FEISHU_REF}"; \
        else \
            echo "demo-desktop: FLATPAK_FEISHU_REF is empty; skipping Feishu"; \
        fi; \
        echo "demo-desktop: installing dwl Wayland tools from the flake"; \
        nix --extra-experimental-features "nix-command flakes" build .#wayland-desktop --out-link /opt/dwl-ctl-wayland; \
        echo "demo-desktop: Flatpak refs: ${FLATPAK_STEAM_REF}, ${FLATPAK_FEISHU_REF}"; \
        echo "demo-desktop: run with --privileged or mount /dev/fuse"; \
    else \
        echo "demo-desktop: DEMO=0; skipping desktop/Flatpak layer"; \
    fi
ENV PATH=/opt/dwl-ctl-wayland/bin:${PATH}
EXPOSE 30000 8080
CMD ["sleep", "infinity"]
