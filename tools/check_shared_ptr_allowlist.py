#!/usr/bin/env python3
"""Fail when std::shared_ptr usage grows outside the reviewed allowlist."""

from __future__ import annotations

import re
import sys
from dataclasses import dataclass
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
SCAN_ROOTS = (
    "engine/include",
    "engine/src",
    "examples",
    "editor",
)
SOURCE_SUFFIXES = {
    ".c",
    ".cc",
    ".cpp",
    ".cxx",
    ".h",
    ".hh",
    ".hpp",
    ".hxx",
    ".inl",
}
TOKENS = (
    "std::shared_ptr<",
    "std::weak_ptr<",
    "std::make_shared<",
)


@dataclass(frozen=True)
class AllowedLine:
    pattern: re.Pattern[str]
    reason: str


ALLOWLIST: dict[Path, tuple[AllowedLine, ...]] = {
    Path("engine/include/leisure/events/event_bus.h"): (
        AllowedLine(
            re.compile(r"EventBus\(\)\s*:\s*state_\(std::make_shared<State>\(\)\)\s*\{\}"),
            "EventSubscription can outlive EventBus and needs weak invalidation.",
        ),
        AllowedLine(
            re.compile(r"std::weak_ptr<State>\s+weak_state\s*=\s*state_;"),
            "EventSubscription stores a weak pin back to shared dispatcher state.",
        ),
        AllowedLine(
            re.compile(r"std::shared_ptr<State>\s+state_;"),
            "EventBus owns shared dispatcher state used by outstanding subscriptions.",
        ),
    ),
    Path("engine/src/serialization/save_system.cpp"): (
        AllowedLine(
            re.compile(
                r"std::shared_ptr<std::mutex>\s+write_mutex\s*=\s*std::make_shared<std::mutex>\(\);"
            ),
            "SaveAsync must pin the write mutex after SaveSystem destruction.",
        ),
        AllowedLine(
            re.compile(r"std::shared_ptr<std::mutex>\s+write_mutex\s*=\s*impl_->write_mutex;"),
            "SaveAsync captures a pinned write mutex for the async job.",
        ),
    ),
}


def iter_source_files() -> list[Path]:
    files: list[Path] = []
    for root in SCAN_ROOTS:
        root_path = ROOT / root
        if not root_path.exists():
            continue
        for path in root_path.rglob("*"):
            if path.is_file() and path.suffix in SOURCE_SUFFIXES:
                files.append(path)
    return sorted(files)


def contains_shared_ptr_token(line: str) -> bool:
    return any(token in line for token in TOKENS)


def main() -> int:
    violations: list[str] = []
    seen_allowlist: set[tuple[Path, int]] = set()
    allowed_occurrences = 0

    for path in iter_source_files():
        relative_path = path.relative_to(ROOT)
        allowed_lines = ALLOWLIST.get(relative_path, ())
        for line_number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), start=1):
            if not contains_shared_ptr_token(line):
                continue

            matching_allowlist = [
                index
                for index, allowed in enumerate(allowed_lines)
                if allowed.pattern.search(line)
            ]
            if matching_allowlist:
                for index in matching_allowlist:
                    seen_allowlist.add((relative_path, index))
                allowed_occurrences += sum(line.count(token) for token in TOKENS)
                continue

            violations.append(f"{relative_path}:{line_number}: {line.strip()}")

    stale_allowlist: list[str] = []
    for relative_path, allowed_lines in ALLOWLIST.items():
        for index, allowed in enumerate(allowed_lines):
            if (relative_path, index) not in seen_allowlist:
                stale_allowlist.append(
                    f"{relative_path}: allowlist entry no longer matched: {allowed.reason}"
                )

    if violations or stale_allowlist:
        if violations:
            print("Unexpected std::shared_ptr usage:", file=sys.stderr)
            for violation in violations:
                print(f"  {violation}", file=sys.stderr)
        if stale_allowlist:
            print("Stale std::shared_ptr allowlist entries:", file=sys.stderr)
            for stale_entry in stale_allowlist:
                print(f"  {stale_entry}", file=sys.stderr)
        return 1

    print(
        f"std::shared_ptr allowlist check passed "
        f"({allowed_occurrences} allowlisted token occurrences)."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
