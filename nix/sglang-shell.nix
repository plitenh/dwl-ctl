{ pkgs }:

pkgs.mkShellNoCC {
  LD_LIBRARY_PATH = "${pkgs.gcc.cc.lib}/lib";

  packages = [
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
    pkgs.zstd
    pkgs.python311
  ];

  shellHook = ''
    echo "[dwl-ctl] sglang source build shell"
  '';
}
