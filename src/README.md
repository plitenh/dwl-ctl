# Source module boundaries

The source is grouped by responsibility:

- `capture/`: `dwl-capture`, a command-line wrapper around `grim`.
- `input/`: Linux `dwl-input` and its uinput library for pointer and keyboard
  events.
- `recognition/vision/`: decoded RGB image processing, region extraction, and
  `pixel_form` serialization.
- `recognition/ocr/`: the C OpenAI-compatible HTTP client, response
  normalization, and `dwl-ctl`.
- `recognition/mm/`: local OCR cache and feedback ledger. PID and screen
  dimensions are attached after cache lookup; this module does not own process
  identity, Wayland surfaces, or fixed ROI lifetimes.
- `recognition/decision/`: `dwl-decide`, which validates and serializes
  reviewable plans from recognition output.

Build the package with `nix build .#dwl-ctl`. It installs `dwl-ctl` and
`dwl-decide`, plus `dwl-capture` and `dwl-input` on Linux. Model servers remain
separate processes. OCR memory stores image fingerprints and normalized
recognition results locally; feedback can create review-only label candidates
and never changes recognition automatically. Decision plans require review and
are not executed by the decision command.
