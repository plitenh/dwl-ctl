{
  description = "dwl-ctl";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
        "x86_64-darwin"
        "aarch64-darwin"
      ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f system nixpkgs.legacyPackages.${system});
    in
    {
      formatter = forAllSystems (_: pkgs: pkgs.nixfmt);

      devShells = forAllSystems (
        _: pkgs: {
          default = import ./nix/devshell.nix { inherit pkgs; };
          ci = import ./nix/devshell.nix { inherit pkgs; };
          sglang = import ./nix/sglang-shell.nix { inherit pkgs; };
        }
      );

      checks = forAllSystems (_: pkgs: import ./nix/checks.nix { inherit pkgs; });

      packages.x86_64-linux.wayland-desktop = nixpkgs.legacyPackages.x86_64-linux.buildEnv {
        name = "dwl-ctl-wayland-desktop";
        paths = with nixpkgs.legacyPackages.x86_64-linux; [
          dwl
          fcitx5
          grim
          slurp
          wlr-randr
          wtype
        ];
        pathsToLink = [
          "/bin"
          "/share"
        ];
      };

      apps.x86_64-linux = import ./nix/sglang.nix {
        pkgs = nixpkgs.legacyPackages.x86_64-linux;
      };

      nixosConfigurations.dwl-ctl-demo = nixpkgs.lib.nixosSystem {
        system = "x86_64-linux";
        modules = [ ./ci/docker/configuration.nix ];
      };
    };
}
