{
  pkgs,
  root ? ../.,
}:

let
  mkApp = name: description: text: {
    type = "app";
    program = "${pkgs.writeShellScript name text}";
    meta.description = description;
  };
in
{
  sglang-local-build =
    mkApp "dwl-ctl-sglang-local-build" "Build SGLang from the local third_party/sglang submodule"
      ''
        set -euo pipefail
        cd "${toString root}"
        if [[ ! -d third_party/sglang/.git ]]; then
          echo "missing SGLang submodule; run: git submodule update --init third_party/sglang" >&2
          exit 1
        fi
        SGLANG_RUNTIME_IMAGE="dwl-ctl:sglang-source-local" bash ci/docker/build.sh sglang-source-local
      '';

  sglang-upstream-build =
    mkApp "dwl-ctl-sglang-upstream-build" "Build SGLang from the upstream git repository"
      ''
        set -euo pipefail
        cd "${toString root}"
        SGLANG_RUNTIME_IMAGE="dwl-ctl:sglang-source-upstream" bash ci/docker/build.sh sglang-source-upstream
      '';

  sglang-local-test =
    mkApp "dwl-ctl-sglang-local-test" "Run the SGLang OCR smoke against the local build"
      ''
        set -euo pipefail
        cd "${toString root}"
        SGLANG_RUNTIME_IMAGE="dwl-ctl:sglang-source-local" bash ci/docker/build.sh run-sglang ci/sglang/serve_ocr.sh
      '';

  sglang-upstream-test =
    mkApp "dwl-ctl-sglang-upstream-test" "Run the SGLang OCR smoke against the upstream build"
      ''
        set -euo pipefail
        cd "${toString root}"
        SGLANG_RUNTIME_IMAGE="dwl-ctl:sglang-source-upstream" bash ci/docker/build.sh run-sglang ci/sglang/serve_ocr.sh
      '';

  recycle-sglang-upstream =
    mkApp "dwl-ctl-recycle-sglang-upstream" "Recycle the upstream SGLang image and build cache"
      ''
        set -euo pipefail
        cd "${toString root}"
        SGLANG_RECYCLE_BUILD_CACHE=1 bash scripts/recycle-sglang-upstream.sh
      '';
}
