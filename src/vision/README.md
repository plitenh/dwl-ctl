# Vision module

This C module contains the recovered `uinput` RGB pixel table, quantized color-boundary model, difference mask helpers, connected-region extraction, and pixel-form serializer.

Coordinates use integer screen pixels with origin at the top-left. The C functions operate on decoded RGB images; Wayland capture, fixed ROI selection, and binding an ROI to a live PID are not implemented here. Those interfaces remain separate follow-up work.

PNG input/output uses libpng. The module is built and exported by the `dwl-ctl` flake package (`vision-ocr` remains a compatibility alias). The pixel-form template and output contract are in `pixel_form.schema.json`. Semantic software labels and task memory are outside this module.
