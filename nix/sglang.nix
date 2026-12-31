{
  pkgs,
}:

let
  inherit (pkgs) lib;

  python = pkgs.python311;

  nativeBuildInputs = [
    pkgs.bash
    pkgs.binutils
    pkgs.cargo
    pkgs.cmake
    pkgs.gcc
    pkgs.git
    pkgs.gnumake
    pkgs.openssl
    pkgs.patchelf
    pkgs.pkg-config
    pkgs.protobuf
    pkgs.rustc
    pkgs.uv
    pkgs.util-linux
    pkgs.zstd
    python
  ];

  rootLocator = ''
    ROOT="''${DWL_CTL_ROOT:-}"
    if [[ -z "$ROOT" ]]; then
      ROOT="$(git rev-parse --show-toplevel 2>/dev/null || true)"
    fi
    if [[ -z "$ROOT" || ! -f "$ROOT/flake.nix" ]]; then
      echo "[sglang] run from inside dwl-ctl or set DWL_CTL_ROOT to the repo root" >&2
      exit 1
    fi
    cd "$ROOT"
  '';

  exportUvSettings = ''
    export UV_DEFAULT_INDEX="''${UV_DEFAULT_INDEX:-https://pypi.org/simple}"
    export UV_HTTP_TIMEOUT="''${UV_HTTP_TIMEOUT:-600}"
    export UV_CONCURRENT_DOWNLOADS="''${UV_CONCURRENT_DOWNLOADS:-16}"
    export UV_LINK_MODE="''${UV_LINK_MODE:-copy}"
  '';

  exportRustRuntime = ''
    export LD_LIBRARY_PATH="${lib.makeLibraryPath [ pkgs.gcc.cc.lib ]}:''${LD_LIBRARY_PATH:-}"
  '';

  mkApp =
    name: description: text:
    let
      script = pkgs.writeShellScript name ''
        set -euo pipefail
        export PATH="${lib.makeBinPath nativeBuildInputs}:''${PATH}"
        ${rootLocator}
        ${exportUvSettings}
        ${exportRustRuntime}
        ${text}
      '';
    in
    {
      type = "app";
      program = "${script}";
      meta.description = description;
    };
in
{
  # Docker target: sglang-source-local. Local submodule build only; CI uses
  # sglang-upstream-build for a clean, reproducible checkout.
  sglang-local-build =
    mkApp "dwl-ctl-sglang-local-build" "Build SGLang from the local benchmarks/cases/sglang submodule"
      ''
        test -f benchmarks/cases/sglang/.git
        VENV="''${SGLANG_VENV:-$ROOT/.venv-sglang}"
        if [[ ! -x "$VENV/bin/python" ]]; then
          echo "[sglang] creating venv at $VENV"
          uv venv --clear --python "${python}/bin/python3.11" "$VENV"
        fi
        uv pip install --python "$VENV/bin/python" --prerelease=allow -v -e "$ROOT/benchmarks/cases/sglang/python"
        "$VENV/bin/python" -c 'import pathlib, sglang; print("sglang", sglang.__version__); print("path", pathlib.Path(sglang.__file__).resolve())'
      '';

  sglang-release = mkApp "dwl-ctl-sglang-release" "Build SGLang wheel and sdist artifacts" ''
    VENV="''${SGLANG_VENV:-$ROOT/.venv-sglang}"
    test -x "$VENV/bin/python" || {
      echo "[sglang] missing $VENV; run: nix run .#sglang-local-build" >&2
      exit 1
    }
    OUT="''${SGLANG_RELEASE_OUT:-$ROOT/artifacts/sglang-dist}"
    mkdir -p "$OUT"
    uv build --sdist --wheel --out-dir "$OUT" "$ROOT/benchmarks/cases/sglang/python"
    ls -lh "$OUT"
  '';

  # Docker target: sglang-source-upstream. This is the reproducible CI path.
  sglang-upstream-build =
    mkApp "dwl-ctl-sglang-upstream-build" "Clone and build SGLang from the upstream git repository"
      ''
        UPSTREAM="''${SGLANG_UPSTREAM_DIR:-$ROOT/artifacts/sglang-upstream}"
        REPO="''${SGLANG_REPO:-https://github.com/plitenh/sglang.git}"
        REF="''${SGLANG_REF:-main}"
        VENV="$UPSTREAM/.venv"
        if [[ ! -d "$UPSTREAM/.git" ]]; then
          rm -rf "$UPSTREAM"
          mkdir -p "$(dirname "$UPSTREAM")"
          git clone --depth 1 --branch "$REF" "$REPO" "$UPSTREAM"
        fi
        # Reusing the checkout must not reuse previously patched or otherwise dirty
        # source: always reset to upstream HEAD and reapply the current patch set.
        git -C "$UPSTREAM" reset --hard
        git -C "$UPSTREAM" clean -fd
        if [[ -d "$ROOT/patches/sglang" ]]; then
          bash "$ROOT/scripts/apply-patches.sh" "$UPSTREAM" "$ROOT/patches/sglang"
        fi
        if [[ ! -x "$VENV/bin/python" ]]; then
          uv venv --clear --python "${python}/bin/python3.11" "$VENV"
        fi
        uv pip install --python "$VENV/bin/python" --prerelease=allow -v -e "$UPSTREAM/python"
        "$VENV/bin/python" -c 'import pathlib, sglang; print("sglang", sglang.__version__); print("path", pathlib.Path(sglang.__file__).resolve())'
      '';

  sglang-local-test = mkApp "dwl-ctl-sglang-local-test" "Smoke-test the local SGLang source build" ''
    VENV="''${SGLANG_VENV:-$ROOT/.venv-sglang}"
    test -x "$VENV/bin/python" || {
      echo "[sglang] missing $VENV; run: nix run .#sglang-local-build" >&2
      exit 1
    }
    "$VENV/bin/python" -c 'import sglang; print("sglang", sglang.__version__)'
    "$VENV/bin/sglang" --help >/dev/null
    if [[ "''${SGLANG_RUN_SERVE:-0}" == "1" ]]; then
      PYTHON="$VENV/bin/python" \
        MODEL_DIR="''${SGLANG_MODEL_DIR:-$ROOT/artifacts/models/ocr}" \
        OUTPUT="''${SGLANG_OUTPUT:-$ROOT/artifacts/outputs/ocr_colors.json}" \
        bash "$ROOT/ci/sglang/serve_ocr.sh"
    fi
  '';

  sglang-upstream-test =
    mkApp "dwl-ctl-sglang-upstream-test" "Smoke-test the upstream SGLang source build"
      ''
        UPSTREAM="''${SGLANG_UPSTREAM_DIR:-$ROOT/artifacts/sglang-upstream}"
        VENV="$UPSTREAM/.venv"
        test -x "$VENV/bin/python" || {
          echo "[sglang] missing $VENV; run: nix run .#sglang-upstream-build" >&2
          exit 1
        }
        "$VENV/bin/python" -c 'import sglang; print("sglang", sglang.__version__)'
        "$VENV/bin/sglang" --help >/dev/null
        if [[ "''${SGLANG_RUN_SERVE:-0}" == "1" ]]; then
          PYTHON="$VENV/bin/python" \
            MODEL_DIR="''${SGLANG_MODEL_DIR:-$ROOT/artifacts/models/ocr}" \
            OUTPUT="''${SGLANG_OUTPUT:-$ROOT/artifacts/outputs/ocr_colors.json}" \
            bash "$ROOT/ci/sglang/serve_ocr.sh"
        fi
      '';

  recycle-sglang-upstream =
    mkApp "dwl-ctl-recycle-sglang-upstream"
      "Remove the upstream SGLang source checkout and optional uv cache"
      ''
        bash "$ROOT/scripts/recycle-sglang-upstream.sh"
      '';
}
