{ pkgs }:

pkgs.mkShellNoCC {
  packages = [
    pkgs.git
    pkgs.uv
    pkgs.python312
    pkgs.ruff
    pkgs.pre-commit
    pkgs.docker-client
    pkgs.gh
    pkgs.jq
    pkgs.just
    pkgs.shellcheck
    pkgs.shfmt
    pkgs.nixfmt
  ];

  shellHook = ''
    echo "[dwl-ctl] devshell ready"
    echo "submodule: third_party/sglang"
  '';
}
