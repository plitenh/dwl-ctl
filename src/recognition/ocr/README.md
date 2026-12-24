# OCR and visual-element recognition

`client.c` reads a pre-captured image, downloads a remote fixture when requested,
and calls an OpenAI-compatible vision endpoint. `serialization.c` validates and
normalizes OCR text, UI/text elements, bounding boxes, and colors.

The default screen coordinate plane is 2560×1440. Pass `--screen-width` and
`--screen-height` to override it, and `--pid PID` when the caller knows the
process owning the image. A missing PID is serialized as `null`; OCR never
infers it. Bounding boxes use integer `bbox_1000: [x1,y1,x2,y2]` coordinates
relative to the entire image.

The default endpoint is `http://127.0.0.1:30000/v1`; override it with
`--base-url`. A compatible Ollama endpoint can also be used. The model server
is started separately.

The OCR model prompt requests JSON with `ocr_text`, `elements`, and `colors`.
Each element has text, a stable kind, a normalized box, and optional confidence.
Plain-text model replies remain readable and are normalized with an empty
elements array.

The final schema is `result.schema.json`. It includes `schema_version: 2`,
`coordinate_space: "normalized_1000"`, PID, screen dimensions, OCR text,
elements, and colors.
