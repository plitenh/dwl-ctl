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
      nativePackages = forAllSystems (
        _: pkgs:
        let
          dwlCtl = pkgs.callPackage ./nix/dwl-ctl.nix { };
        in
        {
          dwl-ctl = dwlCtl;
          default = dwlCtl;
          vision-ocr = dwlCtl;
        }
      );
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

      packages = nativePackages // {
        x86_64-linux = nativePackages.x86_64-linux // {
          wayland-desktop = nixpkgs.legacyPackages.x86_64-linux.buildEnv {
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
        };
      };

      apps.x86_64-linux =
        let
          pkgs = nixpkgs.legacyPackages.x86_64-linux;
          app = {
            type = "app";
            program = "${nativePackages.x86_64-linux.dwl-ctl}/bin/dwl-ctl";
            meta.description = "Run the native dwl-ctl command line tool";
          };
        in
        (import ./nix/sglang.nix { inherit pkgs; })
        # Merge the pinned model pull apps into the existing x86_64-linux app set.
        // (import ./nix/models.nix { inherit pkgs; })
        // {
          dwl-ctl = app;
          default = app;
        };

      nixosConfigurations.dwl-ctl-demo = nixpkgs.lib.nixosSystem {
        system = "x86_64-linux";
        modules = [ ./ci/docker/configuration.nix ];
      };
    };
}
