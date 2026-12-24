# dwl-ctl

`dwl-ctl` is a native C command-line tool and a development workspace for image
processing, OCR, local OCR memory, decision planning, and SGLang experiments.
The recognition command accepts an image file or URL, sends it to a separate
OpenAI-compatible model server, and writes normalized OCR and color data as
JSON.

The project is under active development. Capture, recognition, decision
planning, and input are separate commands. PID discovery, persistent
screen-region tracking, and an automatic capture-to-input loop are not
implemented.

## Development areas

### Image processing and multimodal data

The native image-processing code works on decoded RGB images. It includes a
recovered RGB pixel table, quantized color-boundary helpers, difference masks,
connected-region extraction, and `pixel_form` serialization. The serialized
form describes pixel-space regions and colors; it is not an encoded screenshot.

The current interface does not capture a Wayland surface, select a fixed ROI,
or bind a region to a running process. The pixel-form contract describes
screen-space coordinates, dimensions, and extracted regions.

On Linux, `dwl-capture` invokes `grim` to save a screenshot, and `dwl-input`
provides pointer movement, mouse buttons, and key presses through `/dev/uinput`.
The input coordinate range defaults to 2560×1440. Capture and input are
independent of recognition; the caller provides the screenshot and screen
dimensions.

### OCR and model serving

The `dwl-ctl` executable reads a local image or downloads one from a URL, then
sends it to a separate OpenAI-compatible model endpoint. It normalizes the
response into this shape:

```json
{
  "model": "PaddleOCR-VL-1.6",
  "image_url": "./capture.png",
  "schema_version": 2,
  "coordinate_space": "normalized_1000",
  "pid": null,
  "screen_size": {"width": 2560, "height": 1440},
  "ocr_text": "Recognized text ...",
  "elements": [
    {
      "text": "Continue",
      "kind": "button",
      "bbox_1000": [400, 560, 600, 620],
      "confidence": 0.97
    }
  ],
  "colors": [
    {
      "name": "red",
      "hex": "#ff0000",
      "rgb": [255, 0, 0],
      "count": 1
    }
  ]
}
```

The response contract contains the model name, image source, OCR text, and a
list of normalized colors. The default endpoint is `http://127.0.0.1:30000/v1`,
the default model name is `PaddleOCR-VL-1.6`, and the default output path is
`outputs/ocr_colors.json`. A compatible local Ollama endpoint can also be
used. The model server is not started by the `dwl-ctl` command.

Color extraction is intentionally simple and will be refined as the output
contract and evaluation mature.

Recognition output also includes normalized element boxes, PID, and screen
dimensions. Provide `--pid` when the caller knows the process; otherwise the
serialized PID is `null`. The default coordinate plane is 2560×1440 and can be
overridden with `--screen-width` and `--screen-height`.

### Decision planning

`dwl-decide` reads a schema-v2 recognition result and sends the goal plus
recognized elements to an OpenAI-compatible text model. The default model is
`Qwen4-35B`. It validates target references, maps recognized element centers
to screen pixels, and writes a reviewable plan:

```bash
./result/bin/dwl-decide \
  --input ./outputs/ocr_colors.json \
  --goal "Open the visible settings button" \
  --output ./outputs/decision.json
```

Plans always include `review_required: true`. `dwl-decide` only writes a plan;
it does not execute keyboard or pointer events. Ambiguous requests produce a
`needs_clarification` result. The decision output schema is
[`src/recognition/decision/result.schema.json`](src/recognition/decision/result.schema.json).

### Serialized memory and feedback

When enabled, the client stores normalized OCR JSON in a local SQLite database.
The cache key combines a SHA-256 fingerprint of the image bytes with the model
name; source images are not stored. The default database directory is
`$XDG_STATE_HOME/dwl-ctl` or `$HOME/.local/state/dwl-ctl`. The directory is
created with mode `0700` and the database file with mode `0600`.

Explicit feedback can record success or failure. A corrected transcript can
replace a cached OCR result. A label guess with successful feedback can
contribute to a review-only candidate after three distinct images. Candidates
are not applied automatically and do not update model weights. A failed result
without a correction is invalidated so the next run calls the model again.

This is an OCR L2 cache and feedback ledger, not the complete visual-memory
design. PID identity, Wayland surface/frame generation, fixed-ROI ownership,
geometric history, retention, and expiry are still unresolved.

### SGLang deployment and optimization

SGLang is a separate model-serving process. Its source is tracked as a Git
submodule; project-specific changes are carried as ordered patches under
`patches/sglang/`. Patch notes must record motivation, impact, and benchmark
results, while the repository submodule pointer remains on the upstream/base
commit.

The repository includes local and upstream SGLang build helpers, Docker targets,
and an OCR integration path. SGLang serving requires a compatible model and
GPU environment. Performance or quality changes should include reproducible
measurements with the model, hardware, serving configuration, and relevant
cache or quantization settings.

## Build and run

### Requirements

- Nix with flakes enabled, or a C toolchain with CMake and `pkg-config`.
- `libcurl`, `json-c`, `libpng`, OpenSSL, and SQLite development libraries when
  building outside the provided Nix environment.
- A running OpenAI-compatible model endpoint for live OCR requests.

Clone the repository and initialize its SGLang submodule if you plan to use the
SGLang build or patch workflows:

```bash
git clone https://github.com/plitenh/dwl-ctl.git
cd dwl-ctl
git submodule update --init --recursive
nix develop
```

Build and run the native client:

```bash
nix build .#dwl-ctl
./result/bin/dwl-ctl --help
./result/bin/dwl-decide --help
nix run .#dwl-ctl -- --help
```

`.#vision-ocr` remains as a compatibility alias for `.#dwl-ctl`.

### Try the offline sample

The offline sample exercises response normalization without contacting a model
server:

```bash
nix run .#dwl-ctl -- --parse-sample --no-memory
```

By default, the JSON output is written to `outputs/ocr_colors.json`.

### Send an image to a local model

Start a compatible model server separately, then provide an image and endpoint:

```bash
nix run .#dwl-ctl -- \
  --base-url http://127.0.0.1:30000/v1 \
  --model PaddleOCR-VL-1.6 \
  --image-file ./capture.png \
  --output ./outputs/ocr_colors.json
```

For an OpenAI-compatible Ollama endpoint, for example:

```bash
nix run .#dwl-ctl -- \
  --base-url http://127.0.0.1:11434/v1 \
  --model glm-ocr \
  --image-file ./capture.png
```

Use `--image-url URL` instead of `--image-file PATH` to provide a remote image.
The two options cannot be used together. Run `dwl-ctl --help` for the complete
option list.

On Linux, capture and input can be used as separate steps:

```bash
./result/bin/dwl-capture ./capture.png
./result/bin/dwl-input click 640 360
./result/bin/dwl-input key enter
```

`dwl-input` requires access to `/dev/uinput`. Its pointer coordinate range must
match the screenshot dimensions; pass `WIDTH HEIGHT` to override 2560×1440.

### Memory and feedback options

Memory is enabled by default. Choose a database directory or disable persistence
with `--memory-dir DIR` or `--no-memory`. For example:

```bash
nix run .#dwl-ctl -- \
  --image-file ./capture.png \
  --feedback success \
  --corrected-text "The corrected OCR text"
```

`--corrected-text` and `--label-guess NAME` require `--feedback`. Feedback is
stored locally and cannot be combined with `--no-memory`.

## SGLang and container workflows

Build and inspect the local SGLang development environment with:

```bash
nix run .#sglang-local-build
nix run .#sglang-local-test
```

To run the OCR serving smoke path, provide a compatible model and GPU. The
serving helper accepts `SGLANG_MODEL_DIR`, `SGLANG_MODEL`,
`SGLANG_EXTRA_ARGS`, `SGLANG_HOST`, and `SGLANG_PORT` environment variables.
See [`ci/sglang/serve_ocr.sh`](ci/sglang/serve_ocr.sh) for defaults and
[`nix/sglang.nix`](nix/sglang.nix) for the available build and test apps.

Docker targets and GPU options are documented by:

```bash
bash ci/docker/build.sh help
```

The helper supports CUDA and ROCm SGLang environments, a native client/CI image,
and a desktop demo image. The desktop demo includes a Wayland environment and
optional Flatpak applications; it is a demo/smoke environment, not part of the
native OCR executable.

### Recognition evaluation and sign-off

The checked-in screenshot cases in `ci/recognition/cases.json` cover OCR text,
element boxes, serialized screen metadata, and decision outcomes. The
Datawhale mini-SGLang diagram and logo cases include source page and image URLs
in the manifest. The evaluator combines text accuracy (45%), box matching F1
(35%), serialization checks (10%), and decision scoring (10%).

Every pull request validates the fixture manifest and scorer and builds the
native recognition tools. Model-backed scoring is a manual workflow dispatch:
set `run_recognition_eval`, provide an OpenAI-compatible endpoint reachable
from the runner, and choose the OCR and decision model names. The average score
must meet 0.85; reports and per-case outputs are uploaded as artifacts. The
`recognition-signoff` job then uses a GitHub environment, where repository
administrators can configure required reviewers for human approval.

The model-backed evaluation requires the selected runtime and models to be
available to the runner. Hosted runners cannot reach a developer's localhost;
use a self-hosted runner or an endpoint accessible from the chosen runner.

## Environments and support

- **Nix:** the flake declares `x86_64-linux`, `aarch64-linux`,
  `x86_64-darwin`, and `aarch64-darwin` package and development-shell outputs.
- **Linux:** the Docker and CI workflows currently target Linux. GPU-backed
  SGLang serving needs a compatible NVIDIA/CUDA or AMD/ROCm host and model.
- **macOS:** Darwin flake outputs are declared; the current Wayland desktop and
  GPU serving workflows are Linux-specific.
- **Windows:** there is no first-class Windows build or CI target.
- **Python and uv (planned deprecation):** the native `dwl-ctl` executable is
  C. Python and uv remain
  in SGLang build and integration helpers; they are not required to run the
  native OCR client.

## CI

The GitHub Actions workflow checks Nix metadata and formatting, builds the
SGLang development environment, validates Docker configuration, and runs OCR
and desktop smoke workflows. The live OCR workflow needs a usable model runtime
and compatible GPU; a standard hosted runner may not provide that hardware.

For contribution requirements, protected paths, and the SGLang patch process,
see [`CONTRIBUTING.md`](CONTRIBUTING.md) and [`PROTECT.md`](PROTECT.md).
