{ pkgs }:

pkgs.mkShellNoCC {
  packages = [
    pkgs.cmake
    pkgs.curl
    pkgs.gcc
    pkgs.git
    pkgs.json_c
    pkgs.libpng
    pkgs.pkg-config
    pkgs.openssl
    pkgs.sqlite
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
    echo "submodule: benchmarks/cases/sglang"
  '';
}
