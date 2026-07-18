#!/usr/bin/env python3
"""Validate retained_runtime_ui screenshots.

The checks are intentionally structural rather than pixel-perfect: they verify
that the expected dashboard, controls column, and list panel regions contain
visible UI detail at any framebuffer scale.
"""

from __future__ import annotations

import argparse
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


REGIONS = {
    "dashboard": (0.062, 0.028, 0.938, 0.972),
    "controls": (0.076, 0.153, 0.405, 0.892),
    "list": (0.413, 0.153, 0.923, 0.892),
}


class BmpImage:
    def __init__(self, path: Path) -> None:
        data = path.read_bytes()
        if len(data) < 54 or data[:2] != b"BM":
            raise ValueError(f"{path} is not a BMP file")

        self.path = path
        self.data = data
        self.offset = struct.unpack_from("<I", data, 10)[0]
        self.width = struct.unpack_from("<i", data, 18)[0]
        raw_height = struct.unpack_from("<i", data, 22)[0]
        self.height = abs(raw_height)
        self.bottom_up = raw_height > 0
        self.bits_per_pixel = struct.unpack_from("<H", data, 28)[0]
        if self.width <= 0 or self.height <= 0:
            raise ValueError(f"{path} has invalid dimensions")
        if self.bits_per_pixel not in (24, 32):
            raise ValueError(
                f"{path} uses unsupported {self.bits_per_pixel}-bit pixels")
        row_bytes = self.width * (self.bits_per_pixel // 8)
        self.stride = (row_bytes + 3) & ~3

    def pixel(self, x: int, y: int) -> tuple[int, int, int]:
        row = self.height - 1 - y if self.bottom_up else y
        pixel_size = self.bits_per_pixel // 8
        i = self.offset + row * self.stride + x * pixel_size
        b, g, r = self.data[i:i + 3]
        return r, g, b


def region_bounds(
    image: BmpImage, ratios: tuple[float, float, float, float]
) -> tuple[int, int, int, int]:
    x0, y0, x1, y1 = ratios
    return (
        max(0, min(image.width, int(round(x0 * image.width)))),
        max(0, min(image.height, int(round(y0 * image.height)))),
        max(0, min(image.width, int(round(x1 * image.width)))),
        max(0, min(image.height, int(round(y1 * image.height)))),
    )


def region_stats(
    image: BmpImage, x0: int, y0: int, x1: int, y1: int
) -> dict[str, float]:
    if x1 <= x0 or y1 <= y0:
        raise ValueError("empty region")
    step = max(1, min(x1 - x0, y1 - y0) // 80)
    total = 0
    ui_like = 0
    bright = 0
    colors: set[tuple[int, int, int]] = set()
    for y in range(y0, y1, step):
        for x in range(x0, x1, step):
            color = image.pixel(x, y)
            r, g, b = color
            colors.add(color)
            total += 1
            if max(color) - min(color) > 8 or max(color) > 110:
                ui_like += 1
            if r + g + b > 420:
                bright += 1
    return {
        "total": total,
        "ui_like": ui_like,
        "bright": bright,
        "unique": len(colors),
        "ui_ratio": ui_like / max(1, total),
    }


def validate(path: Path, min_width: int, min_height: int) -> None:
    image = BmpImage(path)
    if image.width < min_width or image.height < min_height:
        raise ValueError(
            f"{path} is {image.width}x{image.height}, expected at least "
            f"{min_width}x{min_height}")

    failures: list[str] = []
    for name, ratios in REGIONS.items():
        stats = region_stats(image, *region_bounds(image, ratios))
        print(
            f"{name}: ui_like={stats['ui_like']}/{stats['total']} "
            f"bright={stats['bright']} unique={stats['unique']}")
        # The list intentionally uses a near-black background; its row
        # separators and labels occupy a smaller fraction than the controls.
        if stats["ui_ratio"] < 0.05:
            failures.append(f"{name} looks blank")
        if stats["unique"] < 8:
            failures.append(f"{name} has too little color variation")

    if failures:
        raise ValueError("; ".join(failures))

    print(
        f"validated {path} {image.width}x{image.height}x"
        f"{image.bits_per_pixel}")


def write_test_bmp(path: Path, width: int = 640, height: int = 360) -> None:
    pixels = bytearray(width * height * 4)

    def fill_region(
        ratios: tuple[float, float, float, float],
        color: tuple[int, int, int],
    ) -> None:
        x0, y0, x1, y1 = region_bounds(BmpImage(path), ratios)
        r, g, b = color
        for y in range(y0, y1):
            row_index = height - 1 - y
            for x in range(x0, x1):
                variation = (x * 3 + y * 5) % 24
                i = (row_index * width + x) * 4
                pixels[i:i + 4] = bytes((
                    min(255, b + variation),
                    min(255, g + variation),
                    min(255, r + variation),
                    255,
                ))

    # Write a valid blank BMP first so region_bounds can reuse BmpImage.
    file_size = 54 + len(pixels)
    header = bytearray()
    header += b"BM"
    header += struct.pack("<IHHI", file_size, 0, 0, 54)
    header += struct.pack("<IiiHHIIiiII", 40, width, height, 1, 32,
                          0, len(pixels), 2835, 2835, 0, 0)
    path.write_bytes(header + pixels)

    for y in range(height):
        for x in range(width):
            shade = 48 + ((x + y) % 32)
            i = (height - 1 - y) * width * 4 + x * 4
            pixels[i:i + 4] = bytes((shade + 22, shade + 12, shade, 255))

    fill_region(REGIONS["dashboard"], (90, 130, 170))
    fill_region(REGIONS["controls"], (190, 220, 235))
    fill_region(REGIONS["list"], (120, 190, 150))
    path.write_bytes(header + pixels)


def run_self_test() -> None:
    with tempfile.TemporaryDirectory() as tmp:
        screenshot = Path(tmp) / "retained_runtime_ui_test.bmp"
        write_test_bmp(screenshot)
        validate(screenshot, 320, 180)


def run_example(executable: Path, artifact_dir: Path) -> Path:
    artifact_dir.mkdir(parents=True, exist_ok=True)
    screenshot = artifact_dir / "retained_runtime_ui.bmp"
    if screenshot.exists():
        screenshot.unlink()
    subprocess.run(
        [str(executable), "--screenshot", str(screenshot)],
        check=True,
        timeout=30,
    )
    return screenshot


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--screenshot", type=Path)
    parser.add_argument("--run-example", type=Path)
    parser.add_argument("--artifact-dir", type=Path)
    parser.add_argument("--min-width", type=int, default=640)
    parser.add_argument("--min-height", type=int, default=360)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()

    try:
        if args.self_test:
            run_self_test()
            return 0

        screenshot = args.screenshot
        if args.run_example:
            if not args.artifact_dir:
                parser.error("--run-example requires --artifact-dir")
            screenshot = run_example(args.run_example, args.artifact_dir)
        if not screenshot:
            parser.error("provide --screenshot, --run-example, or --self-test")

        validate(screenshot, args.min_width, args.min_height)
        return 0
    except (OSError, ValueError, subprocess.CalledProcessError,
            subprocess.TimeoutExpired) as exc:
        print(f"retained_runtime_ui screenshot validation failed: {exc}",
              file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
