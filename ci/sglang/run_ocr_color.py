#!/usr/bin/env python3
"""Invoke the native OCR client for the SGLang integration smoke."""
from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys

DEFAULT_IMAGE_URL = (
    "https://resources.modelscope.cn/race/image/"
    "7a76610c-befe-4f56-8e6a-5f00ed57a0c6.png"
)
DEFAULT_BASE_URL = "http://127.0.0.1:30000/v1"
DEFAULT_MODEL = "PaddleOCR-VL-1.6"


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base-url", default=DEFAULT_BASE_URL)
    parser.add_argument("--model", default=DEFAULT_MODEL)
    image_source = parser.add_mutually_exclusive_group()
    image_source.add_argument("--image-url", default=DEFAULT_IMAGE_URL)
    image_source.add_argument("--image-file")
    parser.add_argument("--output", default="outputs/ocr_colors.json")
    parser.add_argument("--memory-dir")
    parser.add_argument("--no-memory", action="store_true")
    parser.add_argument("--feedback", choices=("success", "failure"))
    parser.add_argument("--label-guess")
    parser.add_argument("--corrected-text")
    parser.add_argument("--task-id")
    parser.add_argument(
        "--parse-sample",
        action="store_true",
        help="write a fixed offline response sample without starting SGLang",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    binary = os.environ.get("DWL_CTL_OCR_BIN", "dwl-ctl")
    resolved = shutil.which(binary) if os.path.basename(binary) == binary else binary
    if not resolved or not os.access(resolved, os.X_OK):
        print(
            "dwl-ctl is missing; build it with `nix build .#dwl-ctl` "
            "or set DWL_CTL_OCR_BIN",
            file=sys.stderr,
        )
        return 127

    command = [
        resolved,
        "--base-url",
        args.base_url,
        "--model",
        args.model,
        "--output",
        args.output,
    ]
    command.extend(
        ["--image-file", args.image_file]
        if args.image_file
        else ["--image-url", args.image_url]
    )
    for option, value in (
        ("--memory-dir", args.memory_dir),
        ("--feedback", args.feedback),
        ("--label-guess", args.label_guess),
        ("--corrected-text", args.corrected_text),
        ("--task-id", args.task_id),
    ):
        if value is not None:
            command.extend((option, value))
    if args.no_memory:
        command.append("--no-memory")
    if args.parse_sample:
        command.append("--parse-sample")
    return subprocess.run(command, check=False).returncode


if __name__ == "__main__":
    sys.exit(main())
