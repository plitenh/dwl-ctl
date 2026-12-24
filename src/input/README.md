# Simulated keyboard and pointer

The Linux `dwl-input` command creates a temporary virtual keyboard/pointer
through `/dev/uinput`. It provides absolute screenshot-pixel movement, left,
middle, and right clicks, plus single key presses.

```sh
dwl-input click 640 360
dwl-input key enter
```

The user must have permission to access `/dev/uinput`. The supplied width and
height define the absolute coordinate range; they must match the coordinate
space used by the screenshot. Pointer commands default to 2560×1440. Pass
`WIDTH HEIGHT` to override the default. The current CLI supports a single
display coordinate space and does not discover monitor layouts or scale factors.

This command is a separate input primitive. Recognition does not invoke it
automatically, and the application does not yet compose capture, OCR, target
selection, and input into an autonomous interaction loop.
