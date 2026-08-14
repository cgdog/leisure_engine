#!/usr/bin/env python3
"""Validate RHI conformance summary and capability artifacts."""

from __future__ import annotations

import argparse
import json
import sys
import tempfile
from pathlib import Path


SUMMARY_SCHEMA = "leisure.rhi_conformance.summary.v1"
CAPABILITIES_SCHEMA = "leisure.rhi_capabilities.v3"

REQUIRED_CAPABILITY_KEYS: dict[str, type] = {
    "supports_compute": bool,
    "supports_buffer_readback": bool,
    "supports_texture_readback": bool,
    "supports_depth_sampling": bool,
    "supports_mrt": bool,
    "supports_timestamp_queries": bool,
    "supports_secondary_command_buffers": bool,
    "supports_descriptor_indexing": bool,
    "supports_bindless_resources": bool,
    "supports_swapchain_capture": bool,
    "supports_compressed_texture_family_bc": bool,
    "supports_compressed_texture_family_etc2": bool,
    "supports_compressed_texture_family_astc": bool,
    "max_color_attachments": int,
    "max_texture_dimension_2d": int,
    "max_storage_buffer_range": int,
    "min_storage_buffer_offset_alignment": int,
}

PUBLIC_TEXTURE_FORMATS = {
    "R8G8B8A8_UNORM",
    "R8G8B8A8_SRGB",
    "B8G8R8A8_UNORM",
    "B8G8R8A8_SRGB",
    "R8_UNORM",
    "R16G16B16A16_SFLOAT",
    "R16G16_SFLOAT",
    "R32G32B32A32_SFLOAT",
    "BC1_RGB_UNORM_BLOCK",
    "BC1_RGB_SRGB_BLOCK",
    "BC1_RGBA_UNORM_BLOCK",
    "BC1_RGBA_SRGB_BLOCK",
    "BC2_UNORM_BLOCK",
    "BC2_SRGB_BLOCK",
    "BC3_UNORM_BLOCK",
    "BC3_SRGB_BLOCK",
    "BC4_UNORM_BLOCK",
    "BC5_UNORM_BLOCK",
    "BC6H_UFLOAT_BLOCK",
    "BC6H_SFLOAT_BLOCK",
    "BC7_UNORM_BLOCK",
    "BC7_SRGB_BLOCK",
    "ETC2_R8G8B8_UNORM_BLOCK",
    "ETC2_R8G8B8_SRGB_BLOCK",
    "ETC2_R8G8B8A8_UNORM_BLOCK",
    "ETC2_R8G8B8A8_SRGB_BLOCK",
    "ASTC_4x4_UNORM_BLOCK",
    "ASTC_4x4_SRGB_BLOCK",
    "D32_SFLOAT",
}


def _load_json(path: Path) -> tuple[object, list[str]]:
    try:
        return json.loads(path.read_text(encoding="utf-8")), []
    except OSError as exc:
        return None, [f"cannot read {path}: {exc}"]
    except json.JSONDecodeError as exc:
        return None, [f"invalid JSON {path}: {exc}"]


def _resolve_artifact_path(summary_path: Path, artifact_path: str) -> Path:
    path = Path(artifact_path)
    if path.is_absolute():
        return path
    if path.exists():
        return path
    return summary_path.parent / path.name


def _validate_capability_artifact(
    path: Path,
    *,
    expected_backend: str,
) -> list[str]:
    data, errors = _load_json(path)
    if errors:
        return errors
    if not isinstance(data, dict):
        return [f"{path}: capability artifact root must be an object"]

    errors = []
    if data.get("schema") != CAPABILITIES_SCHEMA:
        errors.append(
            f"{path}: unsupported schema {data.get('schema')!r}")
    if data.get("backend") != expected_backend:
        errors.append(
            f"{path}: backend {data.get('backend')!r} != "
            f"{expected_backend!r}")
    if not isinstance(data.get("device_name"), str) or not data["device_name"]:
        errors.append(f"{path}: device_name must be a non-empty string")
    if not isinstance(data.get("graphics_queue_available"), bool):
        errors.append(f"{path}: graphics_queue_available must be a bool")

    capabilities = data.get("capabilities")
    if not isinstance(capabilities, dict):
        errors.append(f"{path}: capabilities must be an object")
    else:
        for key, expected_type in REQUIRED_CAPABILITY_KEYS.items():
            value = capabilities.get(key)
            if not isinstance(value, expected_type):
                errors.append(
                    f"{path}: capabilities.{key} must be "
                    f"{expected_type.__name__}")

    texture_formats = data.get("texture_formats")
    if not isinstance(texture_formats, list):
        errors.append(f"{path}: texture_formats must be an array")
        return errors

    seen_formats: set[str] = set()
    for index, entry in enumerate(texture_formats):
        if not isinstance(entry, dict):
            errors.append(f"{path}: texture_formats[{index}] must be object")
            continue
        format_name = entry.get("format")
        if not isinstance(format_name, str) or not format_name:
            errors.append(f"{path}: texture_formats[{index}].format invalid")
            continue
        if format_name in seen_formats:
            errors.append(f"{path}: duplicate texture format {format_name}")
        seen_formats.add(format_name)
        if not isinstance(entry.get("supports_sampled"), bool):
            errors.append(
                f"{path}: {format_name}.supports_sampled must be bool")
        if not isinstance(entry.get("feature_mask"), int):
            errors.append(f"{path}: {format_name}.feature_mask must be int")
        if not isinstance(entry.get("features"), str):
            errors.append(f"{path}: {format_name}.features must be string")

    missing_formats = sorted(PUBLIC_TEXTURE_FORMATS - seen_formats)
    extra_formats = sorted(seen_formats - PUBLIC_TEXTURE_FORMATS)
    for format_name in missing_formats:
        errors.append(f"{path}: missing texture format {format_name}")
    for format_name in extra_formats:
        errors.append(f"{path}: unknown texture format {format_name}")
    return errors


def _validate_artifact_file(
    path: Path,
    *,
    test_name: str,
    label: str,
) -> list[str]:
    try:
        stat = path.stat()
    except OSError as exc:
        return [f"{test_name}: {label} artifact {path} missing: {exc}"]
    if not path.is_file():
        return [f"{test_name}: {label} artifact {path} is not a file"]
    if stat.st_size <= 0:
        return [f"{test_name}: {label} artifact {path} is empty"]
    return []


def validate_summary(summary_path: Path) -> list[str]:
    data, errors = _load_json(summary_path)
    if errors:
        return errors
    if not isinstance(data, dict):
        return ["summary root must be an object"]

    errors = []
    if data.get("schema") != SUMMARY_SCHEMA:
        errors.append(f"unsupported summary schema {data.get('schema')!r}")
    tests = data.get("tests")
    if not isinstance(tests, list):
        return errors + ["summary tests must be an array"]

    statuses = {"passed": 0, "skipped": 0, "failed": 0}
    for index, test in enumerate(tests):
        if not isinstance(test, dict):
            errors.append(f"tests[{index}] must be an object")
            continue
        status = test.get("status")
        if status not in statuses:
            errors.append(f"tests[{index}].status is invalid: {status!r}")
        else:
            statuses[status] += 1
        name = test.get("name")
        backend = test.get("backend")
        artifacts = test.get("artifacts")
        if not isinstance(name, str) or not name:
            errors.append(f"tests[{index}].name must be a non-empty string")
        if not isinstance(backend, str):
            errors.append(f"tests[{index}].backend must be a string")
        if not isinstance(test.get("elapsed_ms"), int):
            errors.append(f"tests[{index}].elapsed_ms must be an int")
        backend_log_messages = test.get("backend_log_messages")
        if (not isinstance(backend_log_messages, int) or
                backend_log_messages < 0):
            errors.append(
                f"tests[{index}].backend_log_messages must be a "
                "non-negative int")
            backend_log_messages = 0
        messages = test.get("messages")
        if not isinstance(messages, list):
            errors.append(f"tests[{index}].messages must be an array")
            messages = []
        for message_index, message in enumerate(messages):
            if not isinstance(message, str):
                errors.append(
                    f"tests[{index}].messages[{message_index}] "
                    "must be a string")
        if not isinstance(artifacts, list):
            errors.append(f"tests[{index}].artifacts must be an array")
            artifacts = []

        artifact_paths_by_label: dict[str, list[Path]] = {}
        for artifact_index, artifact in enumerate(artifacts):
            if not isinstance(artifact, dict):
                errors.append(
                    f"tests[{index}].artifacts[{artifact_index}] "
                    "must be an object")
                continue
            label = artifact.get("label")
            artifact_path = artifact.get("path")
            if not isinstance(label, str) or not label:
                errors.append(
                    f"tests[{index}].artifacts[{artifact_index}].label "
                    "must be a non-empty string")
                continue
            if not isinstance(artifact_path, str) or not artifact_path:
                errors.append(
                    f"tests[{index}].artifacts[{artifact_index}].path "
                    "must be a non-empty string")
                continue
            resolved_path = _resolve_artifact_path(
                summary_path, artifact_path)
            errors.extend(_validate_artifact_file(
                resolved_path, test_name=str(name), label=label))
            artifact_paths_by_label.setdefault(label, []).append(
                resolved_path)

        if status in {"failed", "skipped"}:
            case_logs = artifact_paths_by_label.get("case_log", [])
            if len(case_logs) != 1:
                errors.append(
                    f"{name}: expected exactly one case_log artifact for "
                    f"{status} test, found {len(case_logs)}")
        backend_logs = artifact_paths_by_label.get("backend_log", [])
        if backend_log_messages > 0 and len(backend_logs) != 1:
            errors.append(
                f"{name}: backend_log_messages is {backend_log_messages} "
                f"but found {len(backend_logs)} backend_log artifacts")
        if backend_log_messages == 0 and backend_logs:
            errors.append(
                f"{name}: backend_log artifact present with zero "
                "backend_log_messages")

        if (isinstance(name, str) and
                name.startswith("DeviceAndCapabilitiesAreConsistent/") and
                status == "passed"):
            capability_artifacts = artifact_paths_by_label.get(
                "backend_capabilities", [])
            if len(capability_artifacts) != 1:
                errors.append(
                    f"{name}: expected exactly one backend_capabilities "
                    f"artifact, found {len(capability_artifacts)}")
                continue
            errors.extend(_validate_capability_artifact(
                capability_artifacts[0], expected_backend=str(backend)))

    expected_total = len(tests)
    if data.get("total") != expected_total:
        errors.append(
            f"summary total {data.get('total')!r} != {expected_total}")
    for status, count in statuses.items():
        if data.get(status) != count:
            errors.append(
                f"summary {status} {data.get(status)!r} != {count}")
    return errors


def _capability_artifact(backend: str) -> dict[str, object]:
    return {
        "schema": CAPABILITIES_SCHEMA,
        "backend": backend,
        "device_name": "Test Device",
        "graphics_queue_available": True,
        "capabilities": {
            key: False if value_type is bool else 1
            for key, value_type in REQUIRED_CAPABILITY_KEYS.items()
        },
        "texture_formats": [
            {
                "format": format_name,
                "supports_sampled": format_name == "R8G8B8A8_UNORM",
                "feature_mask": 1,
                "features": "Sampled",
            }
            for format_name in sorted(PUBLIC_TEXTURE_FORMATS)
        ],
    }


def run_self_test() -> int:
    with tempfile.TemporaryDirectory() as temp_dir:
        root = Path(temp_dir)
        cap_path = root / "vulkan.capabilities.json"
        cap_path.write_text(
            json.dumps(_capability_artifact("Vulkan")),
            encoding="utf-8")
        case_log_path = root / "timestamp_skip.log"
        case_log_path.write_text("Metal timestamp queries unsupported\n",
                                 encoding="utf-8")
        summary_path = root / "summary.json"
        summary = {
            "schema": SUMMARY_SCHEMA,
            "total": 2,
            "passed": 1,
            "skipped": 1,
            "failed": 0,
            "tests": [
                {
                    "suite": "CompiledBackends/RHIConformanceTest",
                    "name": "DeviceAndCapabilitiesAreConsistent/Vulkan",
                    "backend": "Vulkan",
                    "status": "passed",
                    "elapsed_ms": 1,
                    "backend_log_messages": 0,
                    "messages": [],
                    "artifacts": [{
                        "label": "backend_capabilities",
                        "path": str(cap_path),
                    }],
                },
                {
                    "suite": "CompiledBackends/RHIConformanceTest",
                    "name": "TimestampQueryPoolRecordsMonotonicTicks/Metal",
                    "backend": "Metal",
                    "status": "skipped",
                    "elapsed_ms": 0,
                    "backend_log_messages": 0,
                    "messages": ["Metal timestamp queries unsupported"],
                    "artifacts": [{
                        "label": "case_log",
                        "path": str(case_log_path),
                    }],
                },
            ],
        }
        summary_path.write_text(json.dumps(summary), encoding="utf-8")
        if validate_summary(summary_path):
            print("self-test failed: valid summary", file=sys.stderr)
            return 1
        invalid_summary = json.loads(json.dumps(summary))
        invalid_summary["tests"][0]["artifacts"] = []
        summary_path.write_text(json.dumps(invalid_summary),
                                encoding="utf-8")
        if not validate_summary(summary_path):
            print("self-test failed: missing artifact", file=sys.stderr)
            return 1
        invalid_summary = json.loads(json.dumps(summary))
        invalid_summary["tests"][1]["artifacts"] = []
        summary_path.write_text(json.dumps(invalid_summary),
                                encoding="utf-8")
        if not validate_summary(summary_path):
            print("self-test failed: missing case log", file=sys.stderr)
            return 1
    print("self-test passed")
    return 0


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Validate RHI conformance summary artifacts.")
    parser.add_argument("--summary", help="path to summary.json")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args(argv)
    if not args.self_test and not args.summary:
        parser.error("--summary is required unless --self-test is used")
    return args


def main(argv: list[str]) -> int:
    args = parse_args(argv)
    if args.self_test:
        return run_self_test()
    errors = validate_summary(Path(args.summary))
    if errors:
        for error in errors:
            print(error, file=sys.stderr)
        return 1
    print(f"validated RHI conformance summary: {args.summary}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
