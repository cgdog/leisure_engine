#!/usr/bin/env python3
"""Compare uncompressed BMP screenshots and emit a small CI-friendly report."""

from __future__ import annotations

import argparse
import json
import math
import struct
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path
from typing import Iterable


@dataclass(frozen=True)
class BmpImage:
    width: int
    height: int
    rgba: bytes


class ScreenshotDiffError(RuntimeError):
    pass


def _read_u16(data: bytes, offset: int) -> int:
    return struct.unpack_from("<H", data, offset)[0]


def _read_u32(data: bytes, offset: int) -> int:
    return struct.unpack_from("<I", data, offset)[0]


def _read_s32(data: bytes, offset: int) -> int:
    return struct.unpack_from("<i", data, offset)[0]


def read_bmp(path: Path) -> BmpImage:
    data = path.read_bytes()
    if len(data) < 54 or data[0:2] != b"BM":
        raise ScreenshotDiffError(f"{path}: not a BMP file")

    pixel_offset = _read_u32(data, 10)
    dib_header_size = _read_u32(data, 14)
    if dib_header_size < 40:
        raise ScreenshotDiffError(
            f"{path}: unsupported DIB header size {dib_header_size}"
        )

    width = _read_s32(data, 18)
    height_field = _read_s32(data, 22)
    planes = _read_u16(data, 26)
    bits_per_pixel = _read_u16(data, 28)
    compression = _read_u32(data, 30)
    if width <= 0 or height_field == 0:
        raise ScreenshotDiffError(f"{path}: invalid dimensions")
    if planes != 1 or compression != 0:
        raise ScreenshotDiffError(
            f"{path}: only uncompressed BMP images are supported"
        )
    if bits_per_pixel not in (24, 32):
        raise ScreenshotDiffError(
            f"{path}: only 24-bit and 32-bit BMP images are supported"
        )

    height = abs(height_field)
    bytes_per_pixel = bits_per_pixel // 8
    row_stride = ((width * bytes_per_pixel + 3) // 4) * 4
    required_bytes = pixel_offset + row_stride * height
    if required_bytes > len(data):
        raise ScreenshotDiffError(f"{path}: truncated pixel data")

    top_down = height_field < 0
    rgba = bytearray(width * height * 4)
    for file_y in range(height):
        image_y = file_y if top_down else height - 1 - file_y
        row_offset = pixel_offset + file_y * row_stride
        for x in range(width):
            src = row_offset + x * bytes_per_pixel
            dst = (image_y * width + x) * 4
            b = data[src + 0]
            g = data[src + 1]
            r = data[src + 2]
            a = data[src + 3] if bytes_per_pixel == 4 else 255
            rgba[dst + 0] = r
            rgba[dst + 1] = g
            rgba[dst + 2] = b
            rgba[dst + 3] = a

    return BmpImage(width=width, height=height, rgba=bytes(rgba))


def write_bmp(path: Path, image: BmpImage) -> None:
    if image.width <= 0 or image.height <= 0:
        raise ScreenshotDiffError("cannot write an empty BMP")
    if len(image.rgba) != image.width * image.height * 4:
        raise ScreenshotDiffError("RGBA data size does not match dimensions")

    path.parent.mkdir(parents=True, exist_ok=True)
    row_bytes = image.width * 4
    pixel_offset = 14 + 40
    image_bytes = row_bytes * image.height
    file_bytes = pixel_offset + image_bytes

    with path.open("wb") as output:
        output.write(b"BM")
        output.write(struct.pack("<IHHI", file_bytes, 0, 0, pixel_offset))
        output.write(
            struct.pack(
                "<IiiHHIIiiII",
                40,
                image.width,
                image.height,
                1,
                32,
                0,
                image_bytes,
                2835,
                2835,
                0,
                0,
            )
        )
        for y in range(image.height - 1, -1, -1):
            row = bytearray(row_bytes)
            for x in range(image.width):
                src = (y * image.width + x) * 4
                dst = x * 4
                row[dst + 0] = image.rgba[src + 2]
                row[dst + 1] = image.rgba[src + 1]
                row[dst + 2] = image.rgba[src + 0]
                row[dst + 3] = 255
            output.write(row)


def compare_images(
    baseline: BmpImage,
    candidate: BmpImage,
    per_channel_tolerance: int,
    diff_scale: float,
) -> tuple[dict[str, object], BmpImage]:
    if baseline.width != candidate.width or baseline.height != candidate.height:
        raise ScreenshotDiffError(
            "dimension mismatch: "
            f"baseline={baseline.width}x{baseline.height}, "
            f"candidate={candidate.width}x{candidate.height}"
        )

    width = baseline.width
    height = baseline.height
    pixels = width * height
    channels = pixels * 3
    total_abs_delta = 0
    total_squared_delta = 0
    max_channel_delta = 0
    mismatch_pixels = 0
    diff_rgba = bytearray(pixels * 4)

    for pixel in range(pixels):
        base_offset = pixel * 4
        max_pixel_delta = 0
        for channel in range(3):
            delta = abs(
                baseline.rgba[base_offset + channel]
                - candidate.rgba[base_offset + channel]
            )
            total_abs_delta += delta
            total_squared_delta += delta * delta
            max_channel_delta = max(max_channel_delta, delta)
            max_pixel_delta = max(max_pixel_delta, delta)

        if max_pixel_delta > per_channel_tolerance:
            mismatch_pixels += 1

        heat = min(255, int(round(max_pixel_delta * diff_scale)))
        diff_rgba[base_offset + 0] = heat
        diff_rgba[base_offset + 1] = 0
        diff_rgba[base_offset + 2] = 0
        diff_rgba[base_offset + 3] = 255

    mean_abs_delta = total_abs_delta / channels if channels else 0.0
    rms_delta = math.sqrt(total_squared_delta / channels) if channels else 0.0
    mismatch_ratio = mismatch_pixels / pixels if pixels else 0.0

    stats = {
        "dimensions": {"width": width, "height": height},
        "pixels": pixels,
        "channels_compared": "rgb",
        "per_channel_tolerance": per_channel_tolerance,
        "max_channel_delta": max_channel_delta,
        "mean_abs_delta": mean_abs_delta,
        "rms_delta": rms_delta,
        "mismatch_pixels": mismatch_pixels,
        "mismatch_ratio": mismatch_ratio,
    }
    diff_image = BmpImage(width=width, height=height, rgba=bytes(diff_rgba))
    return stats, diff_image


def _build_report(
    *,
    status: str,
    baseline: Path,
    candidate: Path,
    thresholds: dict[str, object],
    stats: dict[str, object] | None = None,
    error: str | None = None,
) -> dict[str, object]:
    report: dict[str, object] = {
        "status": status,
        "baseline": str(baseline),
        "candidate": str(candidate),
        "thresholds": thresholds,
    }
    if stats is not None:
        report.update(stats)
    if error:
        report["error"] = error
    return report


def _write_report(report_path: Path | None, report: dict[str, object]) -> None:
    text = json.dumps(report, indent=2, sort_keys=True)
    if report_path:
        report_path.parent.mkdir(parents=True, exist_ok=True)
        report_path.write_text(text + "\n", encoding="utf-8")
    print(text)


def run_compare(args: argparse.Namespace) -> int:
    thresholds = {
        "max_channel_delta": args.max_channel_delta,
        "max_mean_delta": args.max_mean_delta,
        "max_mismatch_ratio": args.max_mismatch_ratio,
    }

    baseline_path = Path(args.baseline)
    candidate_path = Path(args.candidate)
    try:
        baseline = read_bmp(baseline_path)
        candidate = read_bmp(candidate_path)
        stats, diff_image = compare_images(
            baseline,
            candidate,
            args.per_channel_tolerance,
            args.diff_scale,
        )
        passed = (
            stats["max_channel_delta"] <= args.max_channel_delta
            and stats["mean_abs_delta"] <= args.max_mean_delta
            and stats["mismatch_ratio"] <= args.max_mismatch_ratio
        )
        if args.diff:
            write_bmp(Path(args.diff), diff_image)
        report = _build_report(
            status="pass" if passed else "fail",
            baseline=baseline_path,
            candidate=candidate_path,
            thresholds=thresholds,
            stats=stats,
        )
        _write_report(Path(args.report) if args.report else None, report)
        return 0 if passed else 1
    except Exception as exc:
        report = _build_report(
            status="error",
            baseline=baseline_path,
            candidate=candidate_path,
            thresholds=thresholds,
            error=str(exc),
        )
        _write_report(Path(args.report) if args.report else None, report)
        return 1


def _solid_image(width: int, height: int, rgba: Iterable[int]) -> BmpImage:
    color = bytes(rgba)
    return BmpImage(width=width, height=height, rgba=color * (width * height))


def run_self_test() -> int:
    baseline = _solid_image(2, 2, (10, 20, 30, 255))
    candidate = bytearray(baseline.rgba)
    candidate[0] = 14
    candidate_image = BmpImage(2, 2, bytes(candidate))
    stats, diff_image = compare_images(
        baseline, candidate_image, per_channel_tolerance=0, diff_scale=1.0
    )
    if stats["max_channel_delta"] != 4:
        print("self-test failed: max_channel_delta", file=sys.stderr)
        return 1
    if stats["mismatch_pixels"] != 1:
        print("self-test failed: mismatch_pixels", file=sys.stderr)
        return 1
    if len(diff_image.rgba) != 2 * 2 * 4:
        print("self-test failed: diff image size", file=sys.stderr)
        return 1
    with tempfile.TemporaryDirectory() as temp_dir:
        roundtrip_path = Path(temp_dir) / "roundtrip.bmp"
        write_bmp(roundtrip_path, baseline)
        roundtrip = read_bmp(roundtrip_path)
        if roundtrip != baseline:
            print("self-test failed: BMP roundtrip", file=sys.stderr)
            return 1
    print("self-test passed")
    return 0


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=(
            "Compare two uncompressed BMP screenshots and emit a JSON report."
        )
    )
    parser.add_argument("baseline", nargs="?", help="baseline BMP path")
    parser.add_argument("candidate", nargs="?", help="candidate BMP path")
    parser.add_argument(
        "--report",
        help="optional JSON report path; the same report is printed to stdout",
    )
    parser.add_argument(
        "--diff",
        help="optional BMP heatmap path; red intensity marks RGB deltas",
    )
    parser.add_argument(
        "--per-channel-tolerance",
        type=int,
        default=0,
        help="pixel mismatch tolerance per RGB channel before counting a pixel",
    )
    parser.add_argument(
        "--max-channel-delta",
        type=int,
        default=0,
        help="maximum allowed absolute delta for any RGB channel",
    )
    parser.add_argument(
        "--max-mean-delta",
        type=float,
        default=0.0,
        help="maximum allowed mean absolute RGB delta",
    )
    parser.add_argument(
        "--max-mismatch-ratio",
        type=float,
        default=0.0,
        help="maximum allowed ratio of pixels above per-channel tolerance",
    )
    parser.add_argument(
        "--diff-scale",
        type=float,
        default=4.0,
        help="scale factor applied to diff heatmap intensity",
    )
    parser.add_argument(
        "--self-test",
        action="store_true",
        help="run an in-memory smoke test for the diff implementation",
    )
    args = parser.parse_args(argv)
    if args.self_test:
        return args
    if not args.baseline or not args.candidate:
        parser.error("baseline and candidate BMP paths are required")
    if args.per_channel_tolerance < 0:
        parser.error("--per-channel-tolerance must be non-negative")
    if args.max_channel_delta < 0:
        parser.error("--max-channel-delta must be non-negative")
    if args.max_mean_delta < 0.0:
        parser.error("--max-mean-delta must be non-negative")
    if args.max_mismatch_ratio < 0.0:
        parser.error("--max-mismatch-ratio must be non-negative")
    if args.diff_scale < 0.0:
        parser.error("--diff-scale must be non-negative")
    return args


def main(argv: list[str]) -> int:
    args = parse_args(argv)
    if args.self_test:
        return run_self_test()
    return run_compare(args)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
