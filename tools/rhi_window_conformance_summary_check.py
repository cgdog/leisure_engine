#!/usr/bin/env python3
"""Validate RHI window/swapchain conformance summary artifacts."""

from __future__ import annotations

import argparse
import json
import sys
import tempfile
from pathlib import Path


SUMMARY_SCHEMA = "leisure.rhi_window_conformance.summary.v1"
VALID_MODES = {"dry-run", "window", "self-test"}
VALID_STATUSES = {"planned", "passed", "failed"}


def _load_json(path: Path) -> tuple[object, list[str]]:
    try:
        return json.loads(path.read_text(encoding="utf-8")), []
    except OSError as exc:
        return None, [f"cannot read {path}: {exc}"]
    except json.JSONDecodeError as exc:
        return None, [f"invalid JSON {path}: {exc}"]


def _require_int(
    result: dict[str, object],
    key: str,
    errors: list[str],
    *,
    min_value: int = 0,
) -> int:
    value = result.get(key)
    if not isinstance(value, int) or value < min_value:
        errors.append(f"{key} must be an int >= {min_value}")
        return 0
    return value


def _require_bool(
    result: dict[str, object],
    key: str,
    errors: list[str],
) -> bool:
    value = result.get(key)
    if not isinstance(value, bool):
        errors.append(f"{key} must be a bool")
        return False
    return value


def validate_summary(
    summary_path: Path,
    *,
    expected_mode: str | None = None,
    require_passed: bool = False,
) -> list[str]:
    data, errors = _load_json(summary_path)
    if errors:
        return errors
    if not isinstance(data, dict):
        return ["summary root must be an object"]

    errors = []
    if data.get("schema") != SUMMARY_SCHEMA:
        errors.append(f"unsupported schema {data.get('schema')!r}")
    mode = data.get("mode")
    if mode not in VALID_MODES:
        errors.append(f"mode is invalid: {mode!r}")
    if expected_mode is not None and mode != expected_mode:
        errors.append(f"mode {mode!r} != expected {expected_mode!r}")

    results = data.get("results")
    if not isinstance(results, list):
        return errors + ["results must be an array"]
    if data.get("total") != len(results):
        errors.append(f"total {data.get('total')!r} != {len(results)}")
    if not results:
        errors.append("results must not be empty")

    seen_backends: set[str] = set()
    for index, result in enumerate(results):
        if not isinstance(result, dict):
            errors.append(f"results[{index}] must be an object")
            continue

        prefix = f"results[{index}]"
        backend = result.get("backend")
        if not isinstance(backend, str) or not backend:
            errors.append(f"{prefix}.backend must be a non-empty string")
            backend = ""
        if backend in seen_backends:
            errors.append(f"{prefix}.backend duplicates {backend!r}")
        seen_backends.add(backend)

        status = result.get("status")
        if status not in VALID_STATUSES:
            errors.append(f"{prefix}.status is invalid: {status!r}")
        if mode == "dry-run" and status != "planned":
            errors.append(f"{prefix}.status must be planned in dry-run mode")
        if require_passed and status != "passed":
            errors.append(f"{prefix}.status must be passed")

        local_errors: list[str] = []
        window_width = _require_int(
            result, "window_width", local_errors, min_value=1)
        window_height = _require_int(
            result, "window_height", local_errors, min_value=1)
        swapchain_width = _require_int(
            result, "swapchain_width", local_errors)
        swapchain_height = _require_int(
            result, "swapchain_height", local_errors)
        swapchain_images = _require_int(
            result, "swapchain_images", local_errors)
        capture_width = _require_int(
            result, "capture_width", local_errors)
        capture_height = _require_int(
            result, "capture_height", local_errors)
        capture_supported = _require_bool(
            result, "capture_supported", local_errors)
        capture_attempted = _require_bool(
            result, "capture_attempted", local_errors)
        capture_has_pixels = _require_bool(
            result, "capture_has_pixels", local_errors)
        errors.extend(f"{prefix}.{error}" for error in local_errors)

        messages = result.get("messages")
        if not isinstance(messages, list) or not messages:
            errors.append(f"{prefix}.messages must be a non-empty array")
        else:
            for message_index, message in enumerate(messages):
                if not isinstance(message, str) or not message:
                    errors.append(
                        f"{prefix}.messages[{message_index}] "
                        "must be a non-empty string")

        if mode == "dry-run":
            if swapchain_width != 0 or swapchain_height != 0:
                errors.append(
                    f"{prefix}.swapchain dimensions must be 0 in dry-run")
            if swapchain_images != 0:
                errors.append(
                    f"{prefix}.swapchain_images must be 0 in dry-run")
            if capture_attempted or capture_supported or capture_has_pixels:
                errors.append(
                    f"{prefix}.capture flags must be false in dry-run")
        if mode == "window" and status == "passed":
            if swapchain_width < 1 or swapchain_height < 1:
                errors.append(
                    f"{prefix}.swapchain dimensions must be positive")
            if swapchain_images < 1:
                errors.append(f"{prefix}.swapchain_images must be positive")
            if capture_supported and not capture_attempted:
                errors.append(
                    f"{prefix}.capture_supported requires capture_attempted")
            if capture_attempted:
                if capture_width < 1 or capture_height < 1:
                    errors.append(
                        f"{prefix}.capture dimensions must be positive")
                if not capture_has_pixels:
                    errors.append(
                        f"{prefix}.capture_has_pixels must be true")
        if window_width < 1 or window_height < 1:
            errors.append(f"{prefix}.window dimensions must be positive")

    return errors


def _valid_summary(mode: str = "dry-run") -> dict[str, object]:
    status = "planned" if mode == "dry-run" else "passed"
    return {
        "schema": SUMMARY_SCHEMA,
        "mode": mode,
        "total": 1,
        "results": [{
            "backend": "Vulkan",
            "status": status,
            "window_width": 96,
            "window_height": 64,
            "swapchain_width": 0 if mode == "dry-run" else 96,
            "swapchain_height": 0 if mode == "dry-run" else 64,
            "swapchain_images": 0 if mode == "dry-run" else 2,
            "capture_supported": False,
            "capture_attempted": False,
            "capture_width": 0,
            "capture_height": 0,
            "capture_has_pixels": False,
            "messages": ["ok"],
        }],
    }


def run_self_test() -> int:
    with tempfile.TemporaryDirectory() as temp_dir:
        summary_path = Path(temp_dir) / "summary.json"
        summary_path.write_text(json.dumps(_valid_summary("dry-run")),
                                encoding="utf-8")
        if validate_summary(summary_path, expected_mode="dry-run"):
            print("self-test failed: valid dry-run summary", file=sys.stderr)
            return 1
        summary_path.write_text(json.dumps(_valid_summary("window")),
                                encoding="utf-8")
        if validate_summary(
                summary_path,
                expected_mode="window",
                require_passed=True):
            print("self-test failed: valid window summary", file=sys.stderr)
            return 1
        invalid = _valid_summary("dry-run")
        invalid["total"] = 2
        summary_path.write_text(json.dumps(invalid), encoding="utf-8")
        if not validate_summary(summary_path, expected_mode="dry-run"):
            print("self-test failed: invalid total", file=sys.stderr)
            return 1
        invalid = _valid_summary("window")
        invalid["results"][0]["swapchain_width"] = 0
        summary_path.write_text(json.dumps(invalid), encoding="utf-8")
        if not validate_summary(
                summary_path,
                expected_mode="window",
                require_passed=True):
            print("self-test failed: invalid window result", file=sys.stderr)
            return 1
    print("self-test passed")
    return 0


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Validate RHI window conformance summaries.")
    parser.add_argument("--summary", help="path to summary.json")
    parser.add_argument(
        "--expected-mode",
        choices=sorted(VALID_MODES),
        help="require a specific summary mode")
    parser.add_argument(
        "--require-passed",
        action="store_true",
        help="require all backend results to have status 'passed'")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args(argv)
    if not args.self_test and not args.summary:
        parser.error("--summary is required unless --self-test is used")
    return args


def main(argv: list[str]) -> int:
    args = parse_args(argv)
    if args.self_test:
        return run_self_test()
    errors = validate_summary(
        Path(args.summary),
        expected_mode=args.expected_mode,
        require_passed=args.require_passed)
    if errors:
        for error in errors:
            print(error, file=sys.stderr)
        return 1
    print(f"validated RHI window conformance summary: {args.summary}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
