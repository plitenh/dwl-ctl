{
  description = "dwl-ctl";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs = { self, nixpkgs }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
        "x86_64-darwin"
        "aarch64-darwin"
      ];
      forAllSystems = f:
        nixpkgs.lib.genAttrs systems (system: f system nixpkgs.legacyPackages.${system});
    in {
      formatter = forAllSystems (_: pkgs: pkgs.nixfmt);

      devShells = forAllSystems (_: pkgs: {
        default = import ./nix/devshell.nix { inherit pkgs; };
      });

      checks = forAllSystems (_: pkgs: import ./nix/checks.nix { inherit pkgs; });
    };
}
