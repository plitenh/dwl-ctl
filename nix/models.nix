{
  pkgs,
}:

let
  inherit (pkgs) lib;

  python = pkgs.python311;

  runtimeInputs = [
    pkgs.bash
    pkgs.git
    pkgs.uv
    python
  ];

  rootLocator = ''
    ROOT="''${DWL_CTL_ROOT:-}"
    if [[ -z "$ROOT" ]]; then
      ROOT="$(git rev-parse --show-toplevel 2>/dev/null || true)"
    fi
    if [[ -z "$ROOT" || ! -f "$ROOT/flake.nix" ]]; then
      echo "[models] run from inside dwl-ctl or set DWL_CTL_ROOT" >&2
      exit 1
    fi
    cd "$ROOT"
  '';

  mkApp =
    modelName: description:
    let
      script = pkgs.writeShellScript "dwl-ctl-pull-${modelName}" ''
        set -euo pipefail
        export PATH="${lib.makeBinPath runtimeInputs}:''${PATH}"
        export PYTHON_BIN="${python}/bin/python3.11"
        export UV_BIN="${pkgs.uv}/bin/uv"
        ${rootLocator}
        exec bash "$ROOT/ci/models/pull_models.sh" "${modelName}"
      '';
    in
    {
      type = "app";
      program = "${script}";
      meta.description = description;
    };
in
{
  pull-ocr = mkApp "ocr" "Pull the pinned PaddleOCR-VL model into the local model root";
  pull-qwen4 = mkApp "qwen4" "Pull the pinned Qwen4 model into the local model root";
  pull-daisy = mkApp "daisy" "Pull the pinned DaisyRose model into the local model root";
}
