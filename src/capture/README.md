# Screen capture

`dwl-capture` is a small command-line entry point for `grim`. It writes a
Wayland screenshot to the requested path and leaves output selection and
geometry options to grim itself.

```sh
dwl-capture ./capture.png
dwl-capture ./region.png -g '100,100 800x600'
```

The command is installed on Linux builds. Nix wraps it with the `grim`
executable; other installations must provide `grim` on `PATH`. Recognition
accepts an image path separately and does not invoke capture implicitly.
