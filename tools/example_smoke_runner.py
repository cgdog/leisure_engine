#!/usr/bin/env python3
"""Run fixed-frame example smoke captures and collect artifacts."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass, field
from pathlib import Path

from screenshot_diff import (
    BmpImage,
    ScreenshotDiffError,
    read_bmp,
    write_bmp,
)


@dataclass(frozen=True)
class ExampleSpec:
    name: str
    executable: str
    args: tuple[str, ...] = field(default_factory=tuple)
    requires_external_asset: bool = False


EXAMPLES: dict[str, ExampleSpec] = {
    "gaussian_splatting_synthetic": ExampleSpec(
        "gaussian_splatting_synthetic", "gaussian_splatting_synthetic", ("--no-ui",)),
    "gaussian_splatting_bonsai": ExampleSpec(
        "gaussian_splatting_bonsai", "gaussian_splatting_bonsai", ("--no-ui",),
        requires_external_asset=True),
    "primitives": ExampleSpec("primitives", "primitives"),
    "gltf_demo": ExampleSpec("gltf_demo", "gltf_demo"),
    "directional_shadow": ExampleSpec(
        "directional_shadow", "directional_shadow"),
    "post_processing": ExampleSpec("post_processing", "post_processing"),
    "pbr_refraction": ExampleSpec("pbr_refraction", "pbr_refraction"),
    "pbr_scattering": ExampleSpec("pbr_scattering", "pbr_scattering"),
}
BASELINE_MANIFEST_VERSION = 1


def _baseline_manifest_path(
    baseline_dir: Path | None, args: argparse.Namespace) -> Path | None:
    if args.baseline_manifest:
        return Path(args.baseline_manifest)
    if baseline_dir:
        return baseline_dir / "manifest.json"
    return None


def _sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _empty_baseline_manifest() -> dict[str, object]:
    return {
        "schema_version": BASELINE_MANIFEST_VERSION,
        "examples": {},
    }


def _load_baseline_manifest(path: Path) -> tuple[dict[str, object], list[str]]:
    if not path.exists():
        return _empty_baseline_manifest(), []
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except OSError as exc:
        return _empty_baseline_manifest(), [f"cannot read manifest: {exc}"]
    except json.JSONDecodeError as exc:
        return _empty_baseline_manifest(), [f"invalid manifest JSON: {exc}"]
    if not isinstance(data, dict):
        return _empty_baseline_manifest(), ["manifest root must be an object"]
    if data.get("schema_version") != BASELINE_MANIFEST_VERSION:
        return data, [
            "unsupported manifest schema_version: "
            f"{data.get('schema_version')!r}"
        ]
    if not isinstance(data.get("examples"), dict):
        return data, ["manifest examples must be an object"]
    return data, []


def _write_baseline_manifest(path: Path, data: dict[str, object]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    text = json.dumps(data, indent=2, sort_keys=True)
    path.write_text(text + "\n", encoding="utf-8")


def _update_baseline_manifest_entry(
    path: Path, example_name: str, baseline_path: Path) -> list[str]:
    data, errors = _load_baseline_manifest(path)
    if errors:
        return errors
    examples = data.setdefault("examples", {})
    if not isinstance(examples, dict):
        return ["manifest examples must be an object"]
    examples[example_name] = {
        "image": baseline_path.name,
        "sha256": _sha256_file(baseline_path),
        "size_bytes": baseline_path.stat().st_size,
    }
    _write_baseline_manifest(path, data)
    return []


def _validate_baseline_manifest_entry(
    path: Path, example_name: str, baseline_path: Path,
    require_manifest: bool,
) -> tuple[str, list[str]]:
    if not path.exists():
        if require_manifest:
            return "missing", [f"baseline manifest missing: {path}"]
        return "skipped", []

    data, errors = _load_baseline_manifest(path)
    if errors:
        return "fail", errors
    examples = data.get("examples", {})
    if not isinstance(examples, dict):
        return "fail", ["manifest examples must be an object"]
    entry = examples.get(example_name)
    if not isinstance(entry, dict):
        return "missing_entry", [
            f"baseline manifest missing entry: {example_name}"
        ]

    errors = []
    if entry.get("image") != baseline_path.name:
        errors.append(
            "baseline manifest image mismatch: "
            f"{entry.get('image')!r} != {baseline_path.name!r}"
        )
    expected_size = entry.get("size_bytes")
    if expected_size != baseline_path.stat().st_size:
        errors.append(
            "baseline manifest size mismatch: "
            f"{expected_size!r} != {baseline_path.stat().st_size!r}"
        )
    expected_hash = entry.get("sha256")
    actual_hash = _sha256_file(baseline_path)
    if expected_hash != actual_hash:
        errors.append(
            "baseline manifest hash mismatch: "
            f"{expected_hash!r} != {actual_hash!r}"
        )
    return ("fail" if errors else "pass"), errors

PERF_SCHEMA_VERSION = 8
REQUIRED_PERF_KEYS = {
    "schema_version",
    "frames",
    "fixed_frame_mode",
    "target_frame",
    "fixed_delta_time",
    "screenshot",
    "rhi_backend",
    "rhi_device",
    "render_width",
    "render_height",
    "fps",
    "frame_time_ms",
    "raw_frame_time_ms",
    "cpu_frame_time_ms",
    "draw_calls",
    "triangles",
    "scene_draw_calls",
    "scene_triangles",
    "ui_draw_calls",
    "ui_triangles",
    "other_draw_calls",
    "other_triangles",
    "memory",
    "render_graph_profile_summary",
    "render_graph_passes",
    "render_graph_gpu_passes",
    "cpu_scope_profile_summary",
    "cpu_scopes",
    "render_graph_transient_pool",
}
REQUIRED_PROFILE_SUMMARY_KEYS = {
    "cpu_pass_count",
    "cpu_total_time_ms",
    "cpu_max_time_ms",
    "gpu_pass_count",
    "gpu_total_time_ms",
    "gpu_max_time_ms",
    "gpu_timing_available",
}
REQUIRED_CPU_SCOPE_SUMMARY_KEYS = {
    "scope_count",
    "total_time_ms",
    "max_time_ms",
}
REQUIRED_CPU_MEMORY_KEYS = {
    "process_metrics_available",
    "process_resident_bytes",
    "process_private_bytes",
    "tracked_live_bytes",
    "tracked_peak_bytes",
    "tracked_live_allocations",
    "tracked_total_allocations",
}
REQUIRED_GPU_MEMORY_KEYS = {
    "available",
    "allocator_details_available",
    "usage_bytes",
    "budget_bytes",
    "allocator_block_bytes",
    "allocator_allocation_bytes",
    "allocation_count",
    "block_count",
}
REQUIRED_TRANSIENT_POOL_KEYS = {
    "texture_budget_bytes",
    "buffer_budget_bytes",
    "max_idle_releases",
    "enable_oversized_texture_reuse",
    "max_texture_reuse_waste_pixels",
    "max_buffer_reuse_waste_bytes",
    "free_texture_count",
    "free_texture_bytes",
    "free_buffer_count",
    "free_buffer_bytes",
    "in_flight_texture_count",
    "in_flight_texture_bytes",
    "in_flight_buffer_count",
    "in_flight_buffer_bytes",
    "release_serial",
    "texture_allocations",
    "texture_reuses",
    "texture_oversized_reuses",
    "texture_sampled_oversized_reuse_rejections",
    "texture_evictions",
    "buffer_allocations",
    "buffer_reuses",
    "buffer_oversized_reuses",
    "buffer_evictions",
}


def _repo_root() -> Path:
    return Path(__file__).resolve().parents[1]


def _resolve_executable(bin_dir: Path, executable: str) -> Path:
    candidate = bin_dir / executable
    if os.name == "nt" and candidate.suffix.lower() != ".exe":
        exe_candidate = candidate.with_suffix(".exe")
        if exe_candidate.exists():
            return exe_candidate
    return candidate


def _parse_example_list(value: str) -> list[str]:
    names = [name.strip() for name in value.split(",") if name.strip()]
    if not names:
        raise argparse.ArgumentTypeError("example list is empty")
    unknown = [name for name in names if name not in EXAMPLES]
    if unknown:
        raise argparse.ArgumentTypeError(
            "unknown example(s): " + ", ".join(sorted(unknown))
        )
    return names


def _run_command(
    command: list[str],
    *,
    cwd: Path,
    timeout_seconds: float,
    log_path: Path,
) -> tuple[int, str]:
    log_path.parent.mkdir(parents=True, exist_ok=True)
    try:
        completed = subprocess.run(
            command,
            cwd=str(cwd),
            timeout=timeout_seconds,
            text=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            check=False,
        )
        log_path.write_text(completed.stdout, encoding="utf-8")
        return completed.returncode, ""
    except subprocess.TimeoutExpired as exc:
        output = exc.stdout or ""
        if isinstance(output, bytes):
            output = output.decode("utf-8", errors="replace")
        output += f"\nTimed out after {timeout_seconds:.1f} seconds\n"
        log_path.write_text(output, encoding="utf-8")
        return 124, f"timeout after {timeout_seconds:.1f}s"
    except OSError as exc:
        log_path.write_text(str(exc) + "\n", encoding="utf-8")
        return 127, str(exc)


def _validate_perf_report_data(data: object) -> list[str]:
    errors: list[str] = []
    if not isinstance(data, dict):
        return ["perf report root must be a JSON object"]

    missing_keys = sorted(REQUIRED_PERF_KEYS.difference(data))
    if missing_keys:
        errors.append("missing perf key(s): " + ", ".join(missing_keys))

    if data.get("schema_version") != PERF_SCHEMA_VERSION:
        errors.append(
            "unsupported schema_version: "
            f"{data.get('schema_version')!r}"
        )

    if "render_graph_passes" in data and not isinstance(
        data["render_graph_passes"], list
    ):
        errors.append("render_graph_passes must be an array")
    if "render_graph_gpu_passes" in data and not isinstance(
        data["render_graph_gpu_passes"], list
    ):
        errors.append("render_graph_gpu_passes must be an array")
    if "cpu_scopes" in data and not isinstance(data["cpu_scopes"], list):
        errors.append("cpu_scopes must be an array")

    profile_summary = data.get("render_graph_profile_summary")
    if not isinstance(profile_summary, dict):
        errors.append("render_graph_profile_summary must be an object")
    else:
        missing_summary_keys = sorted(
            REQUIRED_PROFILE_SUMMARY_KEYS.difference(profile_summary)
        )
        if missing_summary_keys:
            errors.append(
                "missing profile summary key(s): " +
                ", ".join(missing_summary_keys)
            )

    cpu_scope_summary = data.get("cpu_scope_profile_summary")
    if not isinstance(cpu_scope_summary, dict):
        errors.append("cpu_scope_profile_summary must be an object")
    else:
        missing_cpu_scope_keys = sorted(
            REQUIRED_CPU_SCOPE_SUMMARY_KEYS.difference(cpu_scope_summary)
        )
        if missing_cpu_scope_keys:
            errors.append(
                "missing CPU scope summary key(s): " +
                ", ".join(missing_cpu_scope_keys)
            )

    transient_pool = data.get("render_graph_transient_pool")
    if not isinstance(transient_pool, dict):
        errors.append("render_graph_transient_pool must be an object")
    else:
        missing_pool_keys = sorted(
            REQUIRED_TRANSIENT_POOL_KEYS.difference(transient_pool)
        )
        if missing_pool_keys:
            errors.append(
                "missing transient pool key(s): " +
                ", ".join(missing_pool_keys)
            )
    memory = data.get("memory")
    if not isinstance(memory, dict):
        errors.append("memory must be an object")
    else:
        cpu_memory = memory.get("cpu")
        gpu_memory = memory.get("gpu")
        if not isinstance(cpu_memory, dict):
            errors.append("memory.cpu must be an object")
        else:
            missing_cpu_memory = sorted(
                REQUIRED_CPU_MEMORY_KEYS.difference(cpu_memory)
            )
            if missing_cpu_memory:
                errors.append(
                    "missing CPU memory key(s): " +
                    ", ".join(missing_cpu_memory)
                )
        if not isinstance(gpu_memory, dict):
            errors.append("memory.gpu must be an object")
        else:
            missing_gpu_memory = sorted(
                REQUIRED_GPU_MEMORY_KEYS.difference(gpu_memory)
            )
            if missing_gpu_memory:
                errors.append(
                    "missing GPU memory key(s): " +
                    ", ".join(missing_gpu_memory)
                )
    return errors


def validate_perf_report(path: Path) -> list[str]:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except OSError as exc:
        return [f"cannot read perf report: {exc}"]
    except json.JSONDecodeError as exc:
        return [f"invalid perf report JSON: {exc}"]
    return _validate_perf_report_data(data)


def _validate_screenshot_variation(
    path: Path,
    *,
    min_unique_rgb: int,
    min_channel_range: int,
) -> tuple[dict[str, object], list[str]]:
    try:
        image = read_bmp(path)
    except (OSError, ScreenshotDiffError) as exc:
        return {}, [f"cannot inspect screenshot variation: {exc}"]

    unique_rgb: set[tuple[int, int, int]] = set()
    min_rgb = [255, 255, 255]
    max_rgb = [0, 0, 0]
    for pixel_offset in range(0, len(image.rgba), 4):
        rgb = (
            image.rgba[pixel_offset],
            image.rgba[pixel_offset + 1],
            image.rgba[pixel_offset + 2],
        )
        if len(unique_rgb) < min_unique_rgb:
            unique_rgb.add(rgb)
        for channel in range(3):
            value = rgb[channel]
            min_rgb[channel] = min(min_rgb[channel], value)
            max_rgb[channel] = max(max_rgb[channel], value)

    ranges = [max_rgb[index] - min_rgb[index] for index in range(3)]
    max_channel_range = max(ranges) if ranges else 0
    stats: dict[str, object] = {
        "dimensions": {"width": image.width, "height": image.height},
        "pixels": image.width * image.height,
        "min_unique_rgb": min_unique_rgb,
        "unique_rgb_at_least": len(unique_rgb),
        "min_channel_range": min_channel_range,
        "rgb_channel_ranges": {
            "r": ranges[0],
            "g": ranges[1],
            "b": ranges[2],
        },
        "max_rgb_channel_range": max_channel_range,
    }

    errors: list[str] = []
    if len(unique_rgb) < min_unique_rgb:
        errors.append(
            "screenshot has too little RGB variation: "
            f"unique_rgb_at_least={len(unique_rgb)}, "
            f"required={min_unique_rgb}"
        )
    if max_channel_range < min_channel_range:
        errors.append(
            "screenshot RGB channel range is too small: "
            f"max_rgb_channel_range={max_channel_range}, "
            f"required={min_channel_range}"
        )
    return stats, errors


def _diff_command(
    script_path: Path,
    baseline: Path,
    candidate: Path,
    diff_report: Path,
    diff_image: Path,
    args: argparse.Namespace,
) -> list[str]:
    return [
        sys.executable,
        str(script_path),
        str(baseline),
        str(candidate),
        "--report",
        str(diff_report),
        "--diff",
        str(diff_image),
        "--per-channel-tolerance",
        str(args.per_channel_tolerance),
        "--max-channel-delta",
        str(args.max_channel_delta),
        "--max-mean-delta",
        str(args.max_mean_delta),
        "--max-mismatch-ratio",
        str(args.max_mismatch_ratio),
    ]


def _example_command(
    executable: Path,
    spec: ExampleSpec,
    screenshot_path: Path,
    perf_report_path: Path,
    args: argparse.Namespace,
) -> list[str]:
    return [
        str(executable),
        *spec.args,
        "--fixed-frame",
        str(args.frame),
        "--fixed-dt",
        str(args.fixed_dt),
        "--screenshot",
        str(screenshot_path),
        "--exit-after-screenshot",
        "--perf-report",
        str(perf_report_path),
    ]


def _command_option_value(command: list[str], option: str) -> str | None:
    try:
        index = command.index(option)
    except ValueError:
        return None
    value_index = index + 1
    if value_index >= len(command):
        return None
    return command[value_index]


def _paths_match(left: object, right: object) -> bool:
    """Compare serialized paths without depending on a platform separator."""
    return (
        isinstance(left, str)
        and isinstance(right, str)
        and Path(left) == Path(right)
    )


def _validate_example_command_contract(
    result: dict[str, object],
    args: argparse.Namespace,
) -> list[str]:
    errors: list[str] = []
    command = result.get("command")
    if not isinstance(command, list) or not all(
            isinstance(part, str) for part in command):
        return [f"{result.get('name', '<unknown>')}: command is invalid"]

    name = result.get("name", "<unknown>")
    artifacts = result.get("artifacts")
    if not isinstance(artifacts, dict):
        return [f"{name}: artifacts are missing"]

    fixed_frame = _command_option_value(command, "--fixed-frame")
    if fixed_frame != str(args.frame):
        errors.append(
            f"{name}: --fixed-frame is {fixed_frame!r}, "
            f"expected {args.frame!r}"
        )
    fixed_dt = _command_option_value(command, "--fixed-dt")
    if fixed_dt != str(args.fixed_dt):
        errors.append(
            f"{name}: --fixed-dt is {fixed_dt!r}, "
            f"expected {args.fixed_dt!r}"
        )
    screenshot = _command_option_value(command, "--screenshot")
    if not _paths_match(screenshot, artifacts.get("screenshot")):
        errors.append(
            f"{name}: --screenshot is {screenshot!r}, "
            f"expected {artifacts.get('screenshot')!r}"
        )
    if "--exit-after-screenshot" not in command:
        errors.append(f"{name}: missing --exit-after-screenshot")
    perf_report = _command_option_value(command, "--perf-report")
    if not _paths_match(perf_report, artifacts.get("perf_report")):
        errors.append(
            f"{name}: --perf-report is {perf_report!r}, "
            f"expected {artifacts.get('perf_report')!r}"
        )
    return errors


def validate_command_contract(
    results: list[dict[str, object]],
    args: argparse.Namespace,
) -> list[str]:
    errors: list[str] = []
    for result in results:
        errors.extend(_validate_example_command_contract(result, args))
    return errors


def run_example(
    spec: ExampleSpec,
    *,
    args: argparse.Namespace,
    bin_dir: Path,
    artifact_dir: Path,
    baseline_dir: Path | None,
    baseline_manifest_path: Path | None,
    diff_script: Path,
) -> tuple[dict[str, object], bool]:
    executable = _resolve_executable(bin_dir, spec.executable)
    screenshot_path = artifact_dir / f"{spec.name}.bmp"
    perf_report_path = artifact_dir / f"{spec.name}.perf.json"
    run_log_path = artifact_dir / f"{spec.name}.run.log"
    diff_report_path = artifact_dir / f"{spec.name}.diff.json"
    diff_image_path = artifact_dir / f"{spec.name}.diff.bmp"
    command = _example_command(
        executable, spec, screenshot_path, perf_report_path, args)

    result: dict[str, object] = {
        "name": spec.name,
        "command": command,
        "artifacts": {
            "screenshot": str(screenshot_path),
            "perf_report": str(perf_report_path),
            "run_log": str(run_log_path),
            "diff_report": str(diff_report_path),
            "diff_image": str(diff_image_path),
        },
    }
    if baseline_dir:
        result["baseline"] = str(baseline_dir / f"{spec.name}.bmp")
    if baseline_manifest_path:
        result["baseline_manifest"] = str(baseline_manifest_path)

    if args.dry_run:
        result["status"] = "dry_run"
        return result, True

    if not executable.exists():
        result["status"] = "error"
        result["error"] = f"executable not found: {executable}"
        return result, False

    return_code, run_error = _run_command(
        command,
        cwd=bin_dir,
        timeout_seconds=args.timeout,
        log_path=run_log_path,
    )
    result["return_code"] = return_code
    if run_error:
        result["error"] = run_error

    screenshot_exists = screenshot_path.exists()
    perf_report_exists = perf_report_path.exists()
    result["screenshot_exists"] = screenshot_exists
    result["perf_report_exists"] = perf_report_exists
    if return_code != 0 or not screenshot_exists or not perf_report_exists:
        result["status"] = "fail"
        return result, False

    perf_errors = validate_perf_report(perf_report_path)
    result["perf_report_valid"] = not perf_errors
    if perf_errors:
        result["perf_report_errors"] = perf_errors
        result["status"] = "fail"
        return result, False

    if args.require_screenshot_variation:
        variation_stats, variation_errors = _validate_screenshot_variation(
            screenshot_path,
            min_unique_rgb=args.min_screenshot_unique_rgb,
            min_channel_range=args.min_screenshot_channel_range,
        )
        result["screenshot_variation"] = variation_stats
        result["screenshot_variation_valid"] = not variation_errors
        if variation_errors:
            result["screenshot_variation_errors"] = variation_errors
            result["status"] = "fail"
            return result, False

    if args.update_baseline:
        if not baseline_dir:
            result["status"] = "error"
            result["error"] = "--update-baseline requires --baseline-dir"
            return result, False
        baseline_path = baseline_dir / f"{spec.name}.bmp"
        baseline_path.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(screenshot_path, baseline_path)
        if baseline_manifest_path:
            manifest_errors = _update_baseline_manifest_entry(
                baseline_manifest_path, spec.name, baseline_path)
            result["baseline_manifest_status"] = (
                "updated" if not manifest_errors else "fail")
            if manifest_errors:
                result["baseline_manifest_errors"] = manifest_errors
                result["status"] = "fail"
                return result, False
        result["status"] = "pass"
        result["diff_status"] = "updated_baseline"
        return result, True

    if not baseline_dir:
        result["status"] = "pass"
        result["diff_status"] = "skipped"
        return result, True

    baseline_path = baseline_dir / f"{spec.name}.bmp"
    if not baseline_path.exists():
        result["diff_status"] = "missing_baseline"
        result["baseline"] = str(baseline_path)
        result["status"] = "fail" if args.require_baseline else "pass"
        return result, not args.require_baseline

    if baseline_manifest_path:
        manifest_status, manifest_errors = _validate_baseline_manifest_entry(
            baseline_manifest_path, spec.name, baseline_path,
            args.require_reviewed_baseline)
        result["baseline_manifest_status"] = manifest_status
        if manifest_errors:
            result["baseline_manifest_errors"] = manifest_errors
            result["status"] = "fail"
            return result, False

    diff_log_path = artifact_dir / f"{spec.name}.diff.log"
    diff_cmd = _diff_command(
        diff_script,
        baseline_path,
        screenshot_path,
        diff_report_path,
        diff_image_path,
        args,
    )
    result["diff_command"] = diff_cmd
    diff_return_code, diff_error = _run_command(
        diff_cmd,
        cwd=_repo_root(),
        timeout_seconds=args.timeout,
        log_path=diff_log_path,
    )
    result["diff_return_code"] = diff_return_code
    result["artifacts"]["diff_log"] = str(diff_log_path)
    if diff_error:
        result["diff_error"] = diff_error
    result["diff_status"] = "pass" if diff_return_code == 0 else "fail"
    result["status"] = "pass" if diff_return_code == 0 else "fail"
    return result, diff_return_code == 0


def write_summary(summary_path: Path, summary: dict[str, object]) -> None:
    summary_path.parent.mkdir(parents=True, exist_ok=True)
    text = json.dumps(summary, indent=2, sort_keys=True)
    summary_path.write_text(text + "\n", encoding="utf-8")
    print(text)


def run_self_test() -> int:
    names = _parse_example_list("primitives,gltf_demo,post_processing")
    if names != ["primitives", "gltf_demo", "post_processing"]:
        print("self-test failed: example parsing", file=sys.stderr)
        return 1
    command = _example_command(
        Path("build/bin/primitives"),
        EXAMPLES["primitives"],
        Path("artifacts/primitives.bmp"),
        Path("artifacts/primitives.perf.json"),
        argparse.Namespace(frame=2, fixed_dt=1.0 / 60.0),
    )
    if "--fixed-frame" not in command or "--perf-report" not in command:
        print("self-test failed: command construction", file=sys.stderr)
        return 1
    contract_errors = _validate_example_command_contract(
        {
            "name": "primitives",
            "command": command,
            "artifacts": {
                "screenshot": "artifacts/primitives.bmp",
                "perf_report": "artifacts/primitives.perf.json",
            },
        },
        argparse.Namespace(frame=2, fixed_dt=1.0 / 60.0),
    )
    if contract_errors:
        print("self-test failed: command contract", file=sys.stderr)
        return 1
    parsed = parse_args([
        "--dry-run",
        "--baseline-dir",
        "artifacts/example_smoke/baseline",
        "--update-baseline",
    ])
    if not parsed.update_baseline:
        print("self-test failed: update-baseline parsing", file=sys.stderr)
        return 1
    valid_report = {
        "schema_version": PERF_SCHEMA_VERSION,
        "frames": 2,
        "fixed_frame_mode": True,
        "target_frame": 2,
        "fixed_delta_time": 1.0 / 60.0,
        "screenshot": "artifacts/primitives.bmp",
        "rhi_backend": "Vulkan",
        "rhi_device": "Synthetic test adapter",
        "render_width": 1200,
        "render_height": 800,
        "fps": 60.0,
        "frame_time_ms": 16.6667,
        "raw_frame_time_ms": 16.6667,
        "cpu_frame_time_ms": 1.0,
        "draw_calls": 1,
        "triangles": 2,
        "scene_draw_calls": 1,
        "scene_triangles": 2,
        "ui_draw_calls": 0,
        "ui_triangles": 0,
        "other_draw_calls": 0,
        "other_triangles": 0,
        "memory": {
            "cpu": {
                "process_metrics_available": True,
                "process_resident_bytes": 1024,
                "process_private_bytes": 2048,
                "tracked_live_bytes": 256,
                "tracked_peak_bytes": 512,
                "tracked_live_allocations": 1,
                "tracked_total_allocations": 2,
            },
            "gpu": {
                "available": True,
                "allocator_details_available": True,
                "usage_bytes": 4096,
                "budget_bytes": 8192,
                "allocator_block_bytes": 4096,
                "allocator_allocation_bytes": 3072,
                "allocation_count": 3,
                "block_count": 1,
            },
        },
        "render_graph_profile_summary": {
            "cpu_pass_count": 0,
            "cpu_total_time_ms": 0.0,
            "cpu_max_time_ms": 0.0,
            "gpu_pass_count": 0,
            "gpu_total_time_ms": 0.0,
            "gpu_max_time_ms": 0.0,
            "gpu_timing_available": False,
        },
        "render_graph_passes": [],
        "render_graph_gpu_passes": [],
        "cpu_scope_profile_summary": {
            "scope_count": 0,
            "total_time_ms": 0.0,
            "max_time_ms": 0.0,
        },
        "cpu_scopes": [],
        "render_graph_transient_pool": {
            key: 0 for key in REQUIRED_TRANSIENT_POOL_KEYS
        },
    }
    if _validate_perf_report_data(valid_report):
        print("self-test failed: valid perf schema", file=sys.stderr)
        return 1
    invalid_report = dict(valid_report)
    invalid_report.pop("render_graph_gpu_passes")
    if not _validate_perf_report_data(invalid_report):
        print("self-test failed: invalid perf schema", file=sys.stderr)
        return 1
    with tempfile.TemporaryDirectory() as temp_dir:
        report_path = Path(temp_dir) / "perf.json"
        report_path.write_text(
            json.dumps(valid_report), encoding="utf-8")
        if validate_perf_report(report_path):
            print("self-test failed: perf report file validation",
                  file=sys.stderr)
            return 1
        baseline_path = Path(temp_dir) / "primitives.bmp"
        baseline_path.write_bytes(b"baseline")
        manifest_path = Path(temp_dir) / "manifest.json"
        if _update_baseline_manifest_entry(
                manifest_path, "primitives", baseline_path):
            print("self-test failed: baseline manifest update",
                  file=sys.stderr)
            return 1
        manifest_status, manifest_errors = (
            _validate_baseline_manifest_entry(
                manifest_path, "primitives", baseline_path, True))
        if manifest_status != "pass" or manifest_errors:
            print("self-test failed: baseline manifest validation",
                  file=sys.stderr)
            return 1
        baseline_path.write_bytes(b"changed")
        manifest_status, manifest_errors = (
            _validate_baseline_manifest_entry(
                manifest_path, "primitives", baseline_path, True))
        if manifest_status != "fail" or not manifest_errors:
            print("self-test failed: baseline manifest mismatch",
                  file=sys.stderr)
            return 1
        solid_path = Path(temp_dir) / "solid.bmp"
        solid_image = BmpImage(
            width=2,
            height=2,
            rgba=bytes((24, 24, 24, 255)) * 4,
        )
        write_bmp(solid_path, solid_image)
        _, variation_errors = _validate_screenshot_variation(
            solid_path, min_unique_rgb=2, min_channel_range=1)
        if not variation_errors:
            print("self-test failed: solid screenshot variation",
                  file=sys.stderr)
            return 1
        varied_path = Path(temp_dir) / "varied.bmp"
        varied_image = BmpImage(
            width=2,
            height=2,
            rgba=bytes((
                24, 24, 24, 255,
                25, 24, 24, 255,
                24, 24, 24, 255,
                24, 24, 24, 255,
            )),
        )
        write_bmp(varied_path, varied_image)
        _, variation_errors = _validate_screenshot_variation(
            varied_path, min_unique_rgb=2, min_channel_range=1)
        if variation_errors:
            print("self-test failed: varied screenshot variation",
                  file=sys.stderr)
            return 1
    print("self-test passed")
    return 0


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=(
            "Run fixed-frame example screenshots, perf reports, and optional "
            "baseline diffs."
        )
    )
    parser.add_argument(
        "--examples",
        type=_parse_example_list,
        default=[name for name, spec in EXAMPLES.items() if not spec.requires_external_asset],
        help=(
            "comma-separated example names "
            f"(available: {', '.join(EXAMPLES)})"
        ),
    )
    parser.add_argument("--bin-dir", default="build/bin")
    parser.add_argument(
        "--artifact-dir",
        default="artifacts/example_smoke/current",
        help="directory for screenshots, perf reports, logs, and summary",
    )
    parser.add_argument(
        "--baseline-dir",
        help="optional directory containing <example>.bmp baselines",
    )
    parser.add_argument(
        "--baseline-manifest",
        help=(
            "optional baseline manifest path; defaults to "
            "<baseline-dir>/manifest.json when --baseline-dir is set"
        ),
    )
    parser.add_argument(
        "--summary",
        help="summary JSON path; defaults to <artifact-dir>/summary.json",
    )
    parser.add_argument("--frame", type=int, default=2)
    parser.add_argument("--fixed-dt", type=float, default=1.0 / 60.0)
    parser.add_argument("--timeout", type=float, default=60.0)
    parser.add_argument(
        "--require-baseline",
        action="store_true",
        help="fail when --baseline-dir is set but a baseline image is missing",
    )
    parser.add_argument(
        "--require-reviewed-baseline",
        action="store_true",
        help=(
            "fail when the baseline manifest is missing, lacks the example, "
            "or no longer matches the baseline image"
        ),
    )
    parser.add_argument(
        "--require-screenshot-variation",
        action="store_true",
        help=(
            "fail when a captured screenshot is effectively a uniform clear "
            "image; intended for geometry-present display smoke tests"
        ),
    )
    parser.add_argument(
        "--min-screenshot-unique-rgb",
        type=int,
        default=2,
        help=(
            "minimum number of RGB colors required when "
            "--require-screenshot-variation is set"
        ),
    )
    parser.add_argument(
        "--min-screenshot-channel-range",
        type=int,
        default=1,
        help=(
            "minimum max RGB channel range required when "
            "--require-screenshot-variation is set"
        ),
    )
    parser.add_argument(
        "--update-baseline",
        action="store_true",
        help=(
            "copy successful current screenshots into --baseline-dir instead "
            "of diffing"
        ),
    )
    parser.add_argument("--per-channel-tolerance", type=int, default=0)
    parser.add_argument("--max-channel-delta", type=int, default=4)
    parser.add_argument("--max-mean-delta", type=float, default=0.25)
    parser.add_argument("--max-mismatch-ratio", type=float, default=0.001)
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="write the summary without executing examples",
    )
    parser.add_argument(
        "--validate-command-contract",
        action="store_true",
        help=(
            "validate generated fixed-frame example commands; useful with "
            "--dry-run in no-window CI lanes"
        ),
    )
    parser.add_argument(
        "--self-test",
        action="store_true",
        help="run a script self-test without launching examples",
    )
    args = parser.parse_args(argv)
    if args.self_test:
        return args
    if args.frame <= 0:
        parser.error("--frame must be at least 1")
    if args.fixed_dt <= 0.0:
        parser.error("--fixed-dt must be positive")
    if args.timeout <= 0.0:
        parser.error("--timeout must be positive")
    if args.update_baseline and not args.baseline_dir:
        parser.error("--update-baseline requires --baseline-dir")
    if args.require_reviewed_baseline and not args.baseline_dir:
        parser.error("--require-reviewed-baseline requires --baseline-dir")
    if args.min_screenshot_unique_rgb < 1:
        parser.error("--min-screenshot-unique-rgb must be at least 1")
    if args.min_screenshot_channel_range < 0:
        parser.error("--min-screenshot-channel-range must be non-negative")
    if args.per_channel_tolerance < 0:
        parser.error("--per-channel-tolerance must be non-negative")
    if args.max_channel_delta < 0:
        parser.error("--max-channel-delta must be non-negative")
    if args.max_mean_delta < 0.0:
        parser.error("--max-mean-delta must be non-negative")
    if args.max_mismatch_ratio < 0.0:
        parser.error("--max-mismatch-ratio must be non-negative")
    return args


def main(argv: list[str]) -> int:
    args = parse_args(argv)
    if args.self_test:
        return run_self_test()

    repo_root = _repo_root()
    bin_dir = (repo_root / args.bin_dir).resolve()
    artifact_dir = (repo_root / args.artifact_dir).resolve()
    baseline_dir = (
        (repo_root / args.baseline_dir).resolve()
        if args.baseline_dir else None
    )
    baseline_manifest_path = _baseline_manifest_path(baseline_dir, args)
    if baseline_manifest_path and not baseline_manifest_path.is_absolute():
        baseline_manifest_path = (repo_root / baseline_manifest_path).resolve()
    summary_path = (
        (repo_root / args.summary).resolve()
        if args.summary else artifact_dir / "summary.json"
    )
    diff_script = repo_root / "tools" / "screenshot_diff.py"

    results: list[dict[str, object]] = []
    ok = True
    for name in args.examples:
        result, example_ok = run_example(
            EXAMPLES[name],
            args=args,
            bin_dir=bin_dir,
            artifact_dir=artifact_dir,
            baseline_dir=baseline_dir,
            baseline_manifest_path=baseline_manifest_path,
            diff_script=diff_script,
        )
        results.append(result)
        ok = ok and example_ok
    command_contract_errors: list[str] = []
    if args.validate_command_contract:
        command_contract_errors = validate_command_contract(results, args)
        ok = ok and not command_contract_errors

    summary = {
        "status": "pass" if ok else "fail",
        "dry_run": args.dry_run,
        "command_contract_valid": not command_contract_errors,
        "command_contract_errors": command_contract_errors,
        "bin_dir": str(bin_dir),
        "artifact_dir": str(artifact_dir),
        "baseline_dir": str(baseline_dir) if baseline_dir else "",
        "baseline_manifest": (
            str(baseline_manifest_path) if baseline_manifest_path else ""),
        "update_baseline": args.update_baseline,
        "require_reviewed_baseline": args.require_reviewed_baseline,
        "require_screenshot_variation": args.require_screenshot_variation,
        "min_screenshot_unique_rgb": args.min_screenshot_unique_rgb,
        "min_screenshot_channel_range": args.min_screenshot_channel_range,
        "frame": args.frame,
        "fixed_dt": args.fixed_dt,
        "examples": results,
    }
    write_summary(summary_path, summary)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
