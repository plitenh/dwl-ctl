# OCR memory and feedback learning

This module now provides a local SQLite L2 OCR cache and a feedback ledger:

- Cache key: SHA-256 of image bytes plus the model name. The database stores normalized OCR JSON, not source images.
- Default database: `$XDG_STATE_HOME/dwl-ctl/ocr-memory.sqlite3`, or `$HOME/.local/state/dwl-ctl/ocr-memory.sqlite3`. Override it with `--memory-dir`; use `--no-memory` to disable persistence.
- Feedback: `--feedback success|failure` records an outcome. `--corrected-text` updates the cached OCR result after an explicit correction.
- Learning: `--label-guess` records supervised evidence. A label becomes a review-only candidate after three distinct images have successful feedback. Candidates are never applied automatically and do not update model weights.
- Failed feedback without a correction invalidates the cached OCR result so the next run calls the model again.

The database directory is created with mode `0700`, and the database file is restricted to `0600`. Remove the database to clear the local cache and feedback ledger.

This is only the OCR L2 layer. PID identity, Wayland surface/frame generation, fixed-ROI ownership, geometric coordinates, visual baselines, and record retention/expiry are still unresolved; this module does not claim to implement them.
