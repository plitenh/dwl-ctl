#!/usr/bin/env python3
"""Send one image to a running SGLang server and serialize the OCR/color output.

This is not a mock: the normal path requires an SGLang OpenAI-compatible server
and performs a real HTTP chat-completion request.  The only offline option is
``--parse-sample``, which exercises the response normalizer without a server.
"""
from __future__ import annotations

import argparse
import base64
import json
import pathlib
import re
import sys
import urllib.error
import urllib.request
from typing import Any


DEFAULT_IMAGE_URL = (
    "https://resources.modelscope.cn/race/image/"
    "7a76610c-befe-4f56-8e6a-5f00ed57a0c6.png"
)
DEFAULT_BASE_URL = "http://127.0.0.1:30000/v1"
DEFAULT_MODEL = "PaddlePaddle/PaddleOCR-VL-1.6"

PROMPT = "OCR:"


def http_get_bytes(url: str) -> bytes:
    request = urllib.request.Request(url, headers={"User-Agent": "dwl-ctl-ci/1.0"})
    with urllib.request.urlopen(request, timeout=120) as response:
        return response.read()


def image_data_url(image_bytes: bytes) -> str:
    encoded = base64.b64encode(image_bytes).decode("ascii")
    return f"data:image/png;base64,{encoded}"


def normalize_color(color: dict[str, Any], index: int) -> dict[str, Any]:
    """Normalize one color entry to a stable JSON-friendly shape."""
    if not isinstance(color, dict):
        raise ValueError(f"color[{index}] must be an object")

    name = str(color.get("name") or f"color_{index}")
    hex_value = str(color.get("hex") or "").strip()
    rgb = color.get("rgb")
    if rgb is None:
        try:
            rgb = [int(hex_value.lstrip("#")[i : i + 2], 16) for i in (0, 2, 4)]
        except (ValueError, IndexError) as exc:
            raise ValueError(f"color[{index}] needs rgb or a valid hex value") from exc
    if not isinstance(rgb, (list, tuple)) or len(rgb) != 3:
        raise ValueError(f"color[{index}] rgb must contain exactly three values")

    return {
        "name": name,
        "hex": hex_value or "#000000",
        "rgb": [int(channel) for channel in rgb],
        "count": int(color.get("count") or 1),
    }


def extract_hex_colors(text: str) -> list[dict[str, Any]]:
    """Extract color tokens from free-form OCR output."""
    colors: list[dict[str, Any]] = []
    for hex_value in re.findall(r"#[0-9A-Fa-f]{6}\b|#[0-9A-Fa-f]{3}\b", text):
        hex_value = hex_value.upper()
        if len(hex_value) == 4:
            hex_value = "#" + "".join(channel * 2 for channel in hex_value[1:])
        rgb = [int(hex_value[1:3], 16), int(hex_value[3:5], 16), int(hex_value[5:7], 16)]
        colors.append(
            {
                "name": hex_value,
                "hex": hex_value,
                "rgb": rgb,
                "count": 1,
            }
        )
    return colors


def parse_model_reply(text: str) -> dict[str, Any]:
    """Normalize a JSON or free-form OCR reply into serialized colors."""
    text = text.strip()
    if text.startswith("```"):
        text = text.strip("`")
        if text.startswith("json"):
            text = text[4:]
        text = text.strip()

    payload = None
    try:
        payload = json.loads(text)
    except json.JSONDecodeError:
        start = text.find("{")
        end = text.rfind("}")
        if start >= 0 and end > start:
            try:
                payload = json.loads(text[start : end + 1])
            except json.JSONDecodeError:
                payload = None

    if payload is not None and isinstance(payload, dict) and isinstance(payload.get("colors"), list):
        colors = [normalize_color(color, index) for index, color in enumerate(payload["colors"])]
        return {"ocr_text": "", "colors": colors}

    colors = extract_hex_colors(text)
    return {"ocr_text": text, "colors": colors}


def call_sglang(base_url: str, model: str, image_bytes: bytes) -> dict[str, Any]:
    payload = {
        "model": model,
        "messages": [
            {"role": "system", "content": "Return JSON only."},
            {
                "role": "user",
                "content": [
                    {"type": "text", "text": PROMPT},
                    {
                        "type": "image_url",
                        "image_url": {"url": image_data_url(image_bytes)},
                    },
                ],
            },
        ],
        "temperature": 0,
        "max_tokens": 2048,
    }
    request = urllib.request.Request(
        base_url.rstrip("/") + "/chat/completions",
        data=json.dumps(payload).encode("utf-8"),
        headers={"Content-Type": "application/json", "User-Agent": "dwl-ctl-ci/1.0"},
        method="POST",
    )

    try:
        with urllib.request.urlopen(request, timeout=600) as response:
            body = json.loads(response.read().decode("utf-8"))
    except urllib.error.HTTPError as exc:
        detail = exc.read().decode("utf-8", errors="replace")
        raise RuntimeError(f"SGLang HTTP {exc.code}: {detail}") from exc

    try:
        reply = body["choices"][0]["message"]["content"]
    except (KeyError, IndexError, TypeError) as exc:
        raise RuntimeError(f"unexpected SGLang response shape: {body}") from exc

    return parse_model_reply(str(reply))


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base-url", default=DEFAULT_BASE_URL)
    parser.add_argument("--model", default=DEFAULT_MODEL)
    parser.add_argument("--image-url", default=DEFAULT_IMAGE_URL)
    parser.add_argument("--output", default="/workspace/outputs/ocr_colors.json")
    parser.add_argument(
        "--parse-sample",
        action="store_true",
        help="validate response parsing with a fixed offline sample",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    output_path = pathlib.Path(args.output)

    if args.parse_sample:
        sample = "#ff0000 red, #00ff00 green, rgb(0,0,255)"
        result = parse_model_reply(sample)
        output_path.parent.mkdir(parents=True, exist_ok=True)
        output_path.write_text(
            json.dumps({"model": "sample", "image_url": "sample", **result}, indent=2)
            + "\n",
            encoding="utf-8",
        )
        print(output_path.read_text(encoding="utf-8"))
        return 0

    image_bytes = http_get_bytes(args.image_url)
    parsed = call_sglang(args.base_url, args.model, image_bytes)
    result = {
        "model": args.model,
        "image_url": args.image_url,
        **parsed,
    }
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(result, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
