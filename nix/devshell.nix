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
    pkgs.radare2
    pkgs.file
    pkgs.docker-client
    pkgs.gh
    pkgs.jq
    pkgs.just
    pkgs.shellcheck
    pkgs.shfmt
    pkgs.nixfmt
    pkgs.util-linux
  ];

  shellHook = ''
    echo "[dwl-ctl] devshell ready"
    echo "submodule: benchmarks/cases/sglang"
    echo "submodule: third_party/FreeToken"
  '';
}
