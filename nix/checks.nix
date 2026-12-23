{ pkgs }:

let
  repo-hygiene = pkgs.writeShellApplication {
    name = "dwl-ctl-repo-hygiene";
    runtimeInputs = [
      pkgs.git
      pkgs.shellcheck
      pkgs.shfmt
    ];
    text = ''
      set -euo pipefail
      root="$(git rev-parse --show-toplevel)"

      test -f "$root/.gitmodules"
      test -d "$root/third_party/sglang/.git"
      test -d "$root/patches/sglang"
      test -f "$root/docker/Dockerfile.dev"
      test -f "$root/docker/Dockerfile.rocm"
      test -f "$root/PROTECT.md"
      test -f "$root/CONTRIBUTING.md"

      git -C "$root" submodule status --recursive >/dev/null

      echo "[dwl-ctl] repo hygiene ok"
    '';
  };

  shell-scripts = pkgs.writeShellApplication {
    name = "dwl-ctl-shell-scripts";
    runtimeInputs = [
      pkgs.shellcheck
      pkgs.shfmt
    ];
    text = ''
      set -euo pipefail
      root="$(git rev-parse --show-toplevel)"
      shellcheck "$root"/scripts/*.sh
      shfmt -d "$root"/scripts
      echo "[dwl-ctl] shell scripts ok"
    '';
  };
in {
  inherit repo-hygiene shell-scripts;
}
