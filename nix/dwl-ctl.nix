{
  lib,
  stdenv,
  cmake,
  pkg-config,
  makeWrapper,
  grim,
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
  ]
  ++ lib.optionals stdenv.hostPlatform.isLinux [ makeWrapper ];

  buildInputs = [
    libpng
    curl
    json_c
    openssl
    sqlite
  ]
  ++ lib.optionals stdenv.hostPlatform.isLinux [ grim ];

  cmakeFlags = [ "-DCMAKE_BUILD_TYPE=Release" ];

  postInstall = lib.optionalString stdenv.hostPlatform.isLinux ''
    wrapProgram "$out/bin/dwl-capture" \
      --prefix PATH : "${lib.makeBinPath [ grim ]}"
  '';

  meta = {
    description = "Native C capture, input, vision, OCR, memory, and decision tools for dwl-ctl";
    mainProgram = "dwl-ctl";
    platforms = lib.platforms.unix;
  };
}
