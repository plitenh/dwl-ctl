{
  lib,
  stdenv,
  cmake,
  pkg-config,
  libpng,
  curl,
  json_c,
  openssl,
  sqlite,
}:

stdenv.mkDerivation {
  pname = "dwl-ctl";
  version = "0.1.0";
  src = ../src;

  nativeBuildInputs = [
    cmake
    pkg-config
  ];

  buildInputs = [
    libpng
    curl
    json_c
    openssl
    sqlite
  ];

  cmakeFlags = [ "-DCMAKE_BUILD_TYPE=Release" ];

  meta = {
    description = "Native C vision, OCR, and memory modules for dwl-ctl";
    mainProgram = "dwl-ctl";
    platforms = lib.platforms.unix;
  };
}
