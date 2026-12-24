#!/usr/bin/env python3
"""Run recognition/decision cases and score serialized output against gold data."""

from __future__ import annotations

import argparse
import json
import math
import subprocess
import sys
import unicodedata
from pathlib import Path
from typing import Any


RECOGNITION_DIR = Path(__file__).resolve().parent
MANIFEST = RECOGNITION_DIR / "cases.json"
DEFAULT_SCREEN = {"width": 2560, "height": 1440}


def fail(message: str) -> None:
    raise ValueError(message)


def load_manifest() -> tuple[dict[str, Any], list[dict[str, Any]]]:
    manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
    if manifest.get("schema_version") != 1 or not isinstance(
        manifest.get("cases"), list
    ):
        fail("cases.json must contain schema_version 1 and a cases array")

    seen: set[str] = set()
    for case in manifest["cases"]:
        case_id = case.get("id")
        if not isinstance(case_id, str) or not case_id or case_id in seen:
            fail(f"case id is missing or duplicated: {case_id!r}")
        seen.add(case_id)
        image = (RECOGNITION_DIR / case.get("image", "")).resolve()
        if RECOGNITION_DIR not in image.parents or not image.is_file():
            fail(f"{case_id}: image is missing or outside ci/recognition: {image}")
        if not isinstance(case.get("expected_text"), str):
            fail(f"{case_id}: expected_text must be a string")
        if not isinstance(case.get("expected_elements"), list):
            fail(f"{case_id}: expected_elements must be an array")
        if case.get("expected_decision_status") not in {
            "ready",
            "respond",
            "needs_clarification",
            "no_action",
        }:
            fail(f"{case_id}: unsupported expected decision status")
        if not isinstance(case.get("expected_action_types"), list):
            fail(f"{case_id}: expected_action_types must be an array")
        for element in case["expected_elements"]:
            text = element.get("text")
            bbox = element.get("bbox_1000")
            if not isinstance(text, str) or not isinstance(bbox, list) or len(bbox) != 4:
                fail(f"{case_id}: expected elements need text and four bbox_1000 values")
            if any(type(value) is not int or value < 0 or value > 1000 for value in bbox):
                fail(f"{case_id}: bbox_1000 values must be integers in 0..1000")
            if bbox[0] >= bbox[2] or bbox[1] >= bbox[3]:
                fail(f"{case_id}: bbox_1000 must have positive area")
    return manifest, manifest["cases"]


def normalized_text(text: str) -> str:
    return "".join(
        ch
        for ch in unicodedata.normalize("NFKC", text).casefold()
        if not ch.isspace()
    )


def edit_distance(left: str, right: str) -> int:
    if len(left) < len(right):
        left, right = right, left
    previous = list(range(len(right) + 1))
    for row, left_char in enumerate(left, 1):
        current = [row]
        for column, right_char in enumerate(right, 1):
            current.append(
                min(
                    current[-1] + 1,
                    previous[column] + 1,
                    previous[column - 1] + (left_char != right_char),
                )
            )
        previous = current
    return previous[-1]


def text_accuracy(expected: str, actual: str) -> float:
    expected = normalized_text(expected)
    actual = normalized_text(actual)
    if not expected:
        return 1.0 if not actual else 0.0
    return max(0.0, 1.0 - edit_distance(expected, actual) / len(expected))


def box_iou(left: list[int], right: list[int]) -> float:
    x1 = max(left[0], right[0])
    y1 = max(left[1], right[1])
    x2 = min(left[2], right[2])
    y2 = min(left[3], right[3])
    intersection = max(0, x2 - x1) * max(0, y2 - y1)
    left_area = (left[2] - left[0]) * (left[3] - left[1])
    right_area = (right[2] - right[0]) * (right[3] - right[1])
    union = left_area + right_area - intersection
    return intersection / union if union else 0.0


def element_f1(expected: list[dict[str, Any]], actual: Any) -> float:
    if not isinstance(actual, list):
        return 0.0
    if not expected and not actual:
        return 1.0
    pairs: list[tuple[float, int, int]] = []
    for expected_index, expected_element in enumerate(expected):
        for actual_index, actual_element in enumerate(actual):
            if not isinstance(actual_element, dict):
                continue
            actual_text = actual_element.get("text")
            actual_box = actual_element.get("bbox_1000")
            if not isinstance(actual_text, str) or not (
                isinstance(actual_box, list) and len(actual_box) == 4
            ):
                continue
            expected_text = normalized_text(expected_element["text"])
            predicted_text = normalized_text(actual_text)
            denominator = max(len(expected_text), len(predicted_text), 1)
            similarity = max(
                0.0,
                1.0 - edit_distance(expected_text, predicted_text) / denominator,
            )
            overlap = box_iou(expected_element["bbox_1000"], actual_box)
            if similarity >= 0.4 and overlap >= 0.1:
                pairs.append((similarity * overlap, expected_index, actual_index))

    matched_expected: set[int] = set()
    matched_actual: set[int] = set()
    for _, expected_index, actual_index in sorted(pairs, reverse=True):
        if expected_index in matched_expected or actual_index in matched_actual:
            continue
        matched_expected.add(expected_index)
        matched_actual.add(actual_index)
    denominator = len(expected) + len(actual)
    return 2.0 * len(matched_expected) / denominator if denominator else 1.0


def schema_accuracy(result: dict[str, Any]) -> float:
    score = 0.0
    score += result.get("schema_version") == 2
    score += result.get("coordinate_space") == "normalized_1000"
    score += result.get("pid") == 4242
    score += result.get("screen_size") == DEFAULT_SCREEN
    score += isinstance(result.get("elements"), list)
    return float(score) / 5.0


def decision_accuracy(case: dict[str, Any], decision: dict[str, Any]) -> float:
    checks = [
        decision.get("status") == case["expected_decision_status"],
        [
            action.get("type")
            for action in decision.get("actions", [])
            if isinstance(action, dict)
        ]
        == case["expected_action_types"],
    ]
    for expected in case.get("expected_response_contains", []):
        checks.append(
            expected.casefold() in decision.get("response", "").casefold()
        )
    return sum(checks) / len(checks)


def run_case(
    case: dict[str, Any],
    args: argparse.Namespace,
    output_dir: Path,
) -> tuple[dict[str, Any], dict[str, Any]]:
    recognition_path = output_dir / f"{case['id']}.recognition.json"
    decision_path = output_dir / f"{case['id']}.decision.json"
    image_path = RECOGNITION_DIR / case["image"]
    subprocess.run(
        [
            str(args.dwl_ctl),
            "--base-url",
            args.base_url,
            "--model",
            args.ocr_model,
            "--image-file",
            str(image_path),
            "--pid",
            "4242",
            "--screen-width",
            "2560",
            "--screen-height",
            "1440",
            "--no-memory",
            "--output",
            str(recognition_path),
        ],
        check=True,
    )
    subprocess.run(
        [
            str(args.dwl_decide),
            "--base-url",
            args.base_url,
            "--model",
            args.decision_model,
            "--input",
            str(recognition_path),
            "--goal",
            case["goal"],
            "--output",
            str(decision_path),
        ],
        check=True,
    )
    return (
        json.loads(recognition_path.read_text(encoding="utf-8")),
        json.loads(decision_path.read_text(encoding="utf-8")),
    )


def score_case(
    case: dict[str, Any],
    recognition: dict[str, Any],
    decision: dict[str, Any],
) -> dict[str, Any]:
    text = text_accuracy(case["expected_text"], recognition.get("ocr_text", ""))
    boxes = element_f1(case["expected_elements"], recognition.get("elements"))
    schema = schema_accuracy(recognition)
    decision_score = decision_accuracy(case, decision)
    combined = 0.45 * text + 0.35 * boxes + 0.10 * schema + 0.10 * decision_score
    return {
        "id": case["id"],
        "text_accuracy": round(text, 4),
        "element_f1": round(boxes, 4),
        "serialization_accuracy": round(schema, 4),
        "decision_accuracy": round(decision_score, 4),
        "score": round(combined, 4),
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--validate-only", action="store_true")
    parser.add_argument("--dwl-ctl", type=Path)
    parser.add_argument("--dwl-decide", type=Path)
    parser.add_argument("--base-url", default="http://127.0.0.1:30000/v1")
    parser.add_argument("--ocr-model", default="PaddleOCR-VL-1.6")
    parser.add_argument("--decision-model", default="Qwen4-35B")
    parser.add_argument("--output-dir", type=Path, default=Path("artifacts/recognition"))
    parser.add_argument("--minimum-score", type=float, default=0.85)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()

    try:
        manifest, cases = load_manifest()
    except (OSError, json.JSONDecodeError, ValueError) as error:
        print(f"case validation failed: {error}", file=sys.stderr)
        return 2
    if args.validate_only:
        print(f"validated {len(cases)} recognition cases")
        return 0
    if not args.dwl_ctl or not args.dwl_decide:
        parser.error("--dwl-ctl and --dwl-decide are required unless --validate-only")
    if not math.isfinite(args.minimum_score) or not 0 <= args.minimum_score <= 1:
        parser.error("--minimum-score must be in 0..1")

    args.output_dir.mkdir(parents=True, exist_ok=True)
    case_results = []
    for case in cases:
        recognition, decision = run_case(case, args, args.output_dir)
        case_results.append(score_case(case, recognition, decision))
    score = sum(result["score"] for result in case_results) / len(case_results)
    report = {
        "schema_version": manifest["schema_version"],
        "ocr_model": args.ocr_model,
        "decision_model": args.decision_model,
        "minimum_score": args.minimum_score,
        "score": round(score, 4),
        "passed": score >= args.minimum_score,
        "cases": case_results,
    }
    report_text = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(report_text, encoding="utf-8")
    print(report_text, end="")
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
