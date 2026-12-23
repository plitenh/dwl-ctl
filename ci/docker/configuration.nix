{ config, pkgs, ... }:

{
  boot.isContainer = true;
  networking.hostName = "dwl-ctl-demo";
  networking.firewall.allowedTCPPorts = [
    30000
    8080
  ];

  nix.settings.experimental-features = [
    "nix-command"
    "flakes"
  ];

  services.dbus.enable = true;
  services.flatpak.enable = true;
  xdg.portal = {
    enable = true;
    extraPortals = [ pkgs.xdg-desktop-portal-gtk ];
  };

  system.stateVersion = "27.05";

  environment.systemPackages = with pkgs; [
    flatpak
    fuse3
    dbus
    xdg-utils
    dwl
    wlr-randr
    grim
    slurp
    wtype
    fcitx5
  ];

  users.users.dwl = {
    isNormalUser = true;
    extraGroups = [
      "wheel"
      "video"
      "render"
      "input"
      "audio"
    ];
  };

  security.sudo.wheelNeedsPassword = false;
}
