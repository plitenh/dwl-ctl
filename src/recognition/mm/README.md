# Multimodal OCR memory and feedback learning

This module provides a local SQLite cache for normalized visual-recognition
results and a feedback ledger:

- Cache key: SHA-256 of image bytes plus a versioned model key. The database stores schema-v2 OCR JSON, including element boxes and colors, not source images.
- Default database: `$XDG_STATE_HOME/dwl-ctl/ocr-memory.sqlite3`, or `$HOME/.local/state/dwl-ctl/ocr-memory.sqlite3`. Override it with `--memory-dir`; use `--no-memory` to disable persistence.
- Feedback: `--feedback success|failure` records an outcome. `--corrected-text` updates the cached OCR result after an explicit correction.
- Learning: `--label-guess` records supervised evidence. A label becomes a review-only candidate after three distinct images have successful feedback. Candidates are never applied automatically and do not update model weights.
- Failed feedback without a correction invalidates the cached OCR result so the next run calls the model again.

PID and screen dimensions are attached after cache lookup. PID is frame/process
context and is never reused from an earlier cached recognition.

The database directory is created with mode `0700`, and the database file is restricted to `0600`. Remove the database to clear the local cache and feedback ledger.

This layer supports replay of normalized text and geometry with explicit
feedback. It does not update model weights or automatically promote candidate
labels.
