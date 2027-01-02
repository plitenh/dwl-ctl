"""Read only evidence attributable to a single upstream benchmark invocation."""

from __future__ import annotations

import json
import re
from collections.abc import Iterable
from dataclasses import dataclass, field
from pathlib import Path

UNKNOWN = "unknown"


@dataclass(frozen=True)
class Snapshot:
    file_id: tuple[int, int]
    size: int
    mtime_ns: int
    boundary: bytes

    @classmethod
    def capture(cls, path: Path, append_only: bool) -> Snapshot:
        # Only legacy JSONL needs a marker for truncation followed by regrowth.
        stat = path.stat()
        boundary = b""
        if append_only:
            with path.open("rb") as stream:
                stream.seek(max(0, stat.st_size - 128))
                boundary = stream.read(128)
        return cls((stat.st_dev, stat.st_ino), stat.st_size, stat.st_mtime_ns, boundary)


@dataclass(frozen=True)
class ResultTarget:
    path: Path
    kind: str
    identity: dict[str, str | None] = field(default_factory=dict)

    def matches(self, row: dict) -> bool:
        if self.kind == "batch":
            return row.get("run_name") == self.identity["run_name"]
        # An untagged request must not claim another run's tagged row.
        if row.get("tag") != self.identity["tag"]:
            return False
        return all(str(row[k]) == v for k, v in self.identity.items() if k != "tag" and k in row)

    def snapshot(self) -> dict[Path, Snapshot]:
        if self.kind == "directory":
            paths = [self.path / "metrics.json", *self.path.glob("*/metrics.json")]
        else:
            paths = [self.path]
        return {
            p: Snapshot.capture(p, self.kind in ("batch", "traffic"))
            for p in paths
            if p.is_file() and not p.is_symlink()
        }


def artifact_name(path: Path, output_dir: Path) -> str:
    """Keep the report portable. Do not expose private directories."""
    try:
        return str(path.resolve().relative_to(output_dir))
    except ValueError:
        return path.name


def _read_rows(path: Path, old: Snapshot | None, new: Snapshot) -> list[dict]:
    """Only parse the append interval, never a stale last line."""
    with path.open("rb") as stream:
        if old:
            if old.file_id != new.file_id or old.size >= new.size:
                return []
            stream.seek(old.size - len(old.boundary))
            if stream.read(len(old.boundary)) != old.boundary:
                return []
        try:
            rows = [json.loads(line) for line in stream if line.strip()]
        except ValueError:
            return []
        if stream.tell() != new.size or Snapshot.capture(path, True) != new:
            return []
    return rows if all(isinstance(row, dict) for row in rows) else []


def collect_results(
    record: dict, target: ResultTarget, before: dict[Path, Snapshot], output_dir: Path
) -> None:
    """Preserve raw result references even when the child failed."""
    for path, current in target.snapshot().items():
        old = before.get(path)
        if old == current:
            continue
        artifact = {"path": artifact_name(path, output_dir)}
        record["artifacts"].append(artifact)
        if record["exit_code"] != 0 or target.kind not in ("traffic", "batch"):
            continue
        rows = _read_rows(path, old, current)
        if not rows or not all(target.matches(row) for row in rows):
            continue
        if target.kind == "traffic":
            if len(rows) != 1:
                continue
            traffic_evidence(record, rows[0])
        artifact.update(start=old.size if old else 0, end=current.size, rows=len(rows))


def traffic_evidence(record: dict, row: dict) -> None:
    # The dataset determines the denominator. Report the observed count only.
    completed = row.get("completed")
    if type(completed) is int and completed >= 0:
        record["completed"] = completed

    # 'backend' on a traffic row is the client protocol. server_info only
    # reports resolved configuration, not the kernels used by each layer.
    info = row.get("server_info")
    reported = info.get("quantization") if isinstance(info, dict) else None
    if isinstance(reported, str) and reported.strip() and reported != UNKNOWN:
        record["reported_quantization"] = reported
        record["evidence_source"].append("server_info.quantization")
        if record["requested_quantization"]:
            record["configuration_match"] = record["requested_quantization"] == reported


# Specific SGLang selection messages at ee2f7f1. Never infer a fallback
# from a mismatch, a generic warning or the absence of a warning.
_SELECTION = re.compile(r"\bUsing (awq_marlin|gptq_marlin) kernel\.$")
_FALLBACK = re.compile(
    r"Layer '([\w.]+)' is not supported by (AWQMarlin|AWQMoeMarlin)\. "
    r"Falling back to (unoptimized AWQ|Moe WNA16) kernels\."
)


def log_evidence(lines: Iterable[str], launch: str | None) -> dict:
    """Read pinned Marlin messages only. Explicit GPTQ/AWQ cannot select Marlin here."""
    selected = set()
    events = []
    reused = False
    for line in lines:
        if "reusing the server already running at" in line:
            reused = True
        if match := _SELECTION.search(line.rstrip()):
            selected.add(match[1])
        if match := _FALLBACK.search(line):
            events.append(
                {
                    "layer": match[1],
                    "from": match[2],
                    "to": "awq" if match[3] == "unoptimized AWQ" else "moe_wna16",
                    "reason": "unsupported layer",
                }
            )

    if reused:
        return {"server_reused": True}
    if len(selected) > 1:
        return {}
    backend = next(iter(selected), None)
    if backend and launch not in (None, "marlin", backend):
        return {}
    evidence = {"effective_backend": backend} if backend else {}
    # Both warning patterns refer specifically to AWQMarlin. A GPTQ launch
    # cannot establish attribution for these events.
    if events and (backend or launch) == "awq_marlin":
        evidence.update(fallback=True, fallback_events=events)
    return evidence
