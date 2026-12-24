# OCR module

`client.c` owns local image-file reads, HTTP image download, and the OpenAI-compatible request. It sends the image as a data URL to the local model server. `serialization.c` normalizes the model reply into the `{ocr_text, colors}` response shape. `main.c` provides the `dwl-ctl` CLI.

The default endpoint is `http://127.0.0.1:30000/v1`; override it with `--base-url`. For Ollama, start a compatible local server and pass its OpenAI-compatible endpoint and model, for example `--base-url http://127.0.0.1:11434/v1 --model glm-ocr`. Supply a local capture with `--image-file` or download an image with `--image-url`. The client extracts hexadecimal color tokens from free-form OCR text and accepts the current JSON color response shape.

When enabled, the client uses `mm/` to cache normalized OCR results by SHA-256 image fingerprint and model name. `--feedback success|failure` records explicit outcome feedback; `--corrected-text` stores an accepted correction, while `--label-guess` contributes evidence toward a review-only candidate after three distinct successful images. It does not train or modify the model online.

The client does not preserve OCR word boxes or map text to pixel regions. PID identity, Wayland surface generation, fixed-ROI ownership, and L0/L1 memory remain unimplemented.
