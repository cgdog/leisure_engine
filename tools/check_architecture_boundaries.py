#!/usr/bin/env python3
"""Enforce reviewed Leisure Engine dependency and public-contract boundaries."""

from __future__ import annotations

import re
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
PUBLIC_ROOT = ROOT / "engine/include/leisure"
SOURCE_SUFFIXES = {".h", ".hpp", ".c", ".cc", ".cpp", ".cxx", ".mm"}
INCLUDE_PATTERN = re.compile(
    r'^\s*#\s*include\s*[<"]leisure/([^/]+)/([^>"]+)[>"]'
)

# This is the reviewed top-level public dependency baseline. Removing an edge
# is always allowed. Adding one requires an explicit architecture review and a
# deliberate update here, so new cycles cannot appear silently.
REVIEWED_PUBLIC_MODULE_EDGES = {
    ("animation", "math"),
    ("animation", "render"),
    ("audio", "math"),
    ("core", "animation"),
    ("core", "audio"),
    ("core", "events"),
    ("core", "input"),
    ("core", "math"),
    ("core", "physics"),
    ("core", "render"),
    ("core", "rhi"),
    ("core", "scene"),
    ("core", "ui"),
    ("events", "core"),
    ("input", "math"),
    ("physics", "math"),
    ("render", "core"),
    ("render", "math"),
    ("render", "rhi"),
    ("rhi", "core"),
    ("scene", "core"),
    # GaussianSplatComponent's public tint is the engine Vec4 value type.
    # math has no public module dependencies; this introduces no reverse edge.
    ("scene", "math"),
    ("scene", "render"),
    ("terrain", "math"),
    ("terrain", "render"),
    ("terrain", "scene"),
    ("ui", "input"),
    ("ui", "math"),
    ("ui", "render"),
}

EXPECTED_RENDERER_HANDLE_ALIASES = {
    "ShaderModuleHandle": "RendererHandle<ShaderModuleHandleTag>",
    "ShaderHandle": "RendererHandle<ShaderHandleTag>",
    "MeshHandle": "RendererHandle<MeshHandleTag>",
    "PipelineHandle": "RendererHandle<PipelineHandleTag>",
    "TextureHandle": "RendererHandle<TextureHandleTag>",
    "MaterialHandle": "RendererHandle<MaterialHandleTag>",
    "BufferHandle": "RendererHandle<BufferHandleTag>",
    "InstanceBufferHandle": "BufferHandle",
}


def read_text(path: Path) -> str:
    return path.read_text(encoding="utf-8")


def iter_source_files(root: Path):
    for path in sorted(root.rglob("*")):
        if path.is_file() and path.suffix.lower() in SOURCE_SUFFIXES:
            yield path


def collect_public_edges() -> set[tuple[str, str]]:
    edges: set[tuple[str, str]] = set()
    for path in iter_source_files(PUBLIC_ROOT):
        relative = path.relative_to(PUBLIC_ROOT).as_posix()
        source_module = relative.split("/", 1)[0]
        for line in read_text(path).splitlines():
            match = INCLUDE_PATTERN.match(line)
            if match and match.group(1) != source_module:
                edges.add((source_module, match.group(1)))
    return edges


def find_includes(root: Path, forbidden: tuple[str, ...]) -> list[str]:
    violations: list[str] = []
    for path in iter_source_files(root):
        for number, line in enumerate(read_text(path).splitlines(), start=1):
            if not re.match(r"^\s*#\s*include", line):
                continue
            if any(token in line for token in forbidden):
                relative = path.relative_to(ROOT)
                violations.append(f"{relative}:{number}: {line.strip()}")
    return violations


def find_pattern(root: Path, pattern: re.Pattern[str]) -> list[str]:
    violations: list[str] = []
    for path in iter_source_files(root):
        for number, line in enumerate(read_text(path).splitlines(), start=1):
            if pattern.search(line):
                relative = path.relative_to(ROOT)
                violations.append(f"{relative}:{number}: {line.strip()}")
    return violations


def main() -> int:
    violations: list[str] = []

    engine_header = ROOT / "engine/include/leisure/core/engine.h"
    removed_lifecycle_tokens = (
        "SetApplication(",
        "SetUpdateCallback(",
        "SetRenderCallback(",
        "SetToolUICallback(",
        "SetOverlayUICallback(",
        "SetPreRenderCallback(",
        "SetRenderGraphCallback(",
        "SetCloseRequestCallback(",
        "SetSuspendedTickCallback(",
        "GetLastInitializationResult(",
    )
    engine_header_text = read_text(engine_header)
    for token in removed_lifecycle_tokens:
        if token in engine_header_text:
            violations.append(
                f"{engine_header.relative_to(ROOT)}: removed lifecycle API "
                f"was reintroduced: {token}"
            )

    removed_engine_callback_use = re.compile(
        r"\bengine_?\.Set(?:Application|(?:Update|Render|ToolUI|OverlayUI|"
        r"PreRender|RenderGraph|CloseRequest|SuspendedTick)Callback)\s*\("
    )
    for consumer_root in (ROOT / "examples", ROOT / "editor"):
        violations.extend(
            "consumer bypasses Application lifecycle: " + item
            for item in find_pattern(consumer_root, removed_engine_callback_use)
        )
    user_update_pattern = re.compile(r"\bFramePhase::UserUpdate\b")
    violations.extend(
        "second application update phase was reintroduced: " + item
        for item in find_pattern(ROOT / "engine", user_update_pattern)
    )

    public_impl = ROOT / "engine/include/leisure/render/renderer_impl.h"
    private_impl = ROOT / "engine/src/render/renderer_impl.h"
    if public_impl.exists():
        violations.append(
            "renderer_impl.h is private implementation and must not be in "
            "engine/include"
        )
    if not private_impl.exists():
        violations.append("private engine/src/render/renderer_impl.h is missing")

    backend_violations = find_includes(
        ROOT / "engine/src/rhi/backend", ("renderer_impl.h",)
    )
    violations.extend(
        f"RHI backend depends on Renderer implementation: {item}"
        for item in backend_violations
    )

    renderer_reverse_dependencies = find_includes(
        ROOT / "engine/src/render",
        ("leisure/core/world.h", "leisure/scene/"),
    )
    violations.extend(
        f"Renderer reads mutable World/Scene state: {item}"
        for item in renderer_reverse_dependencies
    )

    world_public_violations = find_includes(
        ROOT / "engine/include/leisure/core",
        (
            "leisure/render/renderer",
            "leisure/render/render_graph",
            "leisure/rhi/",
            "window.h",
        ),
    )
    # The rule above is intentionally limited to world.h; other core facade
    # headers still have reviewed dependencies that Milestone 1 will unwind.
    world_public_violations = [
        item for item in world_public_violations if "core\\world.h:" in item or "core/world.h:" in item
    ]
    violations.extend(
        f"World public API owns presentation/render implementation detail: {item}"
        for item in world_public_violations
    )

    world_source_violations = find_includes(
        ROOT / "engine/src/core",
        ("renderer_impl.h", "render_graph.h", "leisure/rhi/", "window.h"),
    )
    world_source_violations = [
        item for item in world_source_violations if "core\\world.cpp:" in item or "core/world.cpp:" in item
    ]
    violations.extend(
        f"World implementation owns presentation/render implementation detail: {item}"
        for item in world_source_violations
    )

    public_edges = collect_public_edges()
    unexpected_edges = sorted(public_edges - REVIEWED_PUBLIC_MODULE_EDGES)
    violations.extend(
        f"unreviewed public module dependency: {source} -> {target}"
        for source, target in unexpected_edges
    )

    handles_path = ROOT / "engine/include/leisure/render/handles.h"
    handles_text = read_text(handles_path)
    aliases = dict(
        re.findall(r"^using\s+(\w+Handle)\s*=\s*([^;]+);", handles_text, re.MULTILINE)
    )
    for alias, expected in EXPECTED_RENDERER_HANDLE_ALIASES.items():
        actual = aliases.get(alias)
        if actual != expected:
            violations.append(
                f"{handles_path.relative_to(ROOT)}: {alias} must remain {expected}; "
                f"found {actual!r}"
            )
    integral_alias = re.search(
        r"^using\s+\w+Handle\s*=\s*(?:u?int\d*_t|size_t|unsigned|long)",
        handles_text,
        re.MULTILINE,
    )
    if integral_alias:
        violations.append(
            f"{handles_path.relative_to(ROOT)}: renderer handle regressed to an integral alias"
        )

    if violations:
        print("Architecture boundary violations:", file=sys.stderr)
        for violation in violations:
            print(f"  {violation}", file=sys.stderr)
        return 1

    removed_edges = REVIEWED_PUBLIC_MODULE_EDGES - public_edges
    print(
        "Architecture boundary check passed "
        f"({len(public_edges)} reviewed public module edges, "
        f"{len(removed_edges)} baseline edges removed)."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
