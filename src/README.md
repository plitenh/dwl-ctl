# Source module boundaries

The native source is split along the plan's three boundaries:

- `vision/`: C image pixels, region extraction, and `pixel_form` serialization.
- `ocr/`: C OpenAI-compatible HTTP client, response normalization, and the `dwl-ctl` command-line client. It defaults to `127.0.0.1:30000/v1` and can also call a local Ollama endpoint.
- `mm/`: local OCR L2 cache and feedback ledger. It does not own process identity, Wayland surfaces, or fixed ROI lifetimes.

Build and export the product with `nix build .#dwl-ctl`; run it with `nix run .#dwl-ctl`. The executable is available at `result/bin/dwl-ctl`. `.#vision-ocr` remains as a compatibility alias. Model servers remain separate processes. OCR memory stores exact image fingerprints and normalized text locally; feedback can create review-only label candidates and never changes recognition automatically.
