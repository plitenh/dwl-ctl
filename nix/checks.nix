{ pkgs }:

let
  root = ../.;

  repo-hygiene =
    pkgs.runCommand "dwl-ctl-repo-hygiene"
      {
        nativeBuildInputs = [
          pkgs.git
          pkgs.shellcheck
          pkgs.shfmt
        ];
        inherit root;
      }
      ''
        set -euo pipefail
        test -f "$root/.gitmodules"
        test -d "$root/patches/sglang"
        test -f "$root/PROTECT.md"
        test -f "$root/CONTRIBUTING.md"
        test -f "$root/.github/CODEOWNERS"
        test -f "$root/.github/pull_request_template.md"
        test -f "$root/ci/docker/Dockerfile"
        test -f "$root/ci/docker/build.sh"
        test -f "$root/ci/docker/configuration.nix"
        test -f "$root/ci/validation/cases.py"
        test -f "$root/ci/validation/run_validation.py"
        test -f "$root/ci/sglang/run_ocr_color.py"
        test -f "$root/ci/sglang/serve_ocr.sh"
        test -f "$root/ci/freetoken/serve_models.sh"
        test -f "$root/ci/models/pull_models.sh"
        test -f "$root/ci/wayland/wayland_flatpak_steam.sh"
        test -f "$root/nix/sglang.nix"
        test -f "$root/scripts/recycle-sglang-upstream.sh"
        test -f "$root/benchmarks/scripts/run_bench.sh"
        test -f "$root/benchmarks/scripts/run_upstream.py"
        test -f "$root/benchmarks/upstream_benchmarks.json"
        test -f "$root/benchmarks/cases/datasets.json"
        test -f "$root/docs/recon.md"
        test ! -e "$root/docker"
        test -s "$root/README.md"
        test ! -e "$root/.github/workflows/pr.yml"
        touch "$out"
      '';

  shell-scripts =
    pkgs.runCommand "dwl-ctl-shell-scripts"
      {
        nativeBuildInputs = [
          pkgs.shellcheck
          pkgs.shfmt
          pkgs.findutils
        ];
        inherit root;
      }
      ''
        set -euo pipefail
        while IFS= read -r file; do
          shellcheck "$file"
          shfmt -d "$file"
        done < <(find "$root/scripts" "$root/ci" "$root/benchmarks" -type f -name '*.sh' -print | sort)
        touch "$out"
      '';

  python-syntax =
    pkgs.runCommand "dwl-ctl-python-syntax"
      {
        nativeBuildInputs = [ pkgs.python3 ];
        inherit root;
      }
      ''
            set -euo pipefail
            python3 - "$root" <<'PY'
        import ast
        import pathlib
        import sys

        root = pathlib.Path(sys.argv[1])
        for path in root.rglob("*.py"):
            ast.parse(path.read_text(), filename=str(path))
        PY
            touch "$out"
      '';

  ci-config =
    pkgs.runCommand "dwl-ctl-ci-config"
      {
        nativeBuildInputs = [
          pkgs.python3
          pkgs.python3Packages.pyyaml
        ];
        inherit root;
      }
      ''
        set -euo pipefail
        python3 - "$root" <<'PY'
        import pathlib
        import sys

        import yaml

        root = pathlib.Path(sys.argv[1])
        with (root / ".github/workflows/ci.yml").open() as stream:
            yaml.safe_load(stream)
        PY
        touch "$out"
      '';
in
{
  inherit
    repo-hygiene
    shell-scripts
    python-syntax
    ci-config
    ;
}
