#!/usr/bin/env python3
"""Generate and validate offline shader artifact manifests."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
import tempfile
from pathlib import Path


MANIFEST_SCHEMA_VERSION = 2
DEFAULT_ENTRY_POINT = "main"
DEFAULT_TARGET = "spirv"
DEFAULT_ARTIFACT_EXTENSION = ".spv"


def _repo_root() -> Path:
    return Path(__file__).resolve().parents[1]


def _sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _source_bytes(path: Path) -> bytes:
    """Return canonical source bytes independent of checkout line endings."""
    data = path.read_bytes()
    return data.replace(b"\r\n", b"\n").replace(b"\r", b"\n")


def _source_fingerprint(path: Path) -> tuple[str, int]:
    data = _source_bytes(path)
    return hashlib.sha256(data).hexdigest(), len(data)


def _relative_to_root(path: Path, root: Path) -> str:
    return path.relative_to(root).as_posix()


def _shader_sources(shader_root: Path) -> list[Path]:
    return sorted(shader_root.rglob("*.slang"))


def _artifact_path_for_source(source_path: Path) -> Path:
    return source_path.with_suffix(DEFAULT_ARTIFACT_EXTENSION)


_INCLUDE_PREFIX = re.compile(r"^\s*#\s*include\b")
_LITERAL_INCLUDE = re.compile(
    r'^\s*#\s*include\s*["<]([^">]+)[">]'
)


def _source_dependencies(
    source_path: Path, shader_root: Path
) -> tuple[list[Path], list[str]]:
    shader_root = shader_root.resolve()
    dependencies: set[Path] = set()
    visited: set[Path] = set()
    errors: list[str] = []

    def scan(path: Path) -> None:
        resolved_source = path.resolve()
        try:
            resolved_source.relative_to(shader_root)
        except ValueError:
            errors.append(
                f"shader dependency escapes shader root: {resolved_source}"
            )
            return
        if resolved_source in visited:
            return
        visited.add(resolved_source)
        try:
            lines = resolved_source.read_text(encoding="utf-8").splitlines()
        except (OSError, UnicodeError) as exc:
            errors.append(f"cannot read shader dependency {path}: {exc}")
            return
        for line_number, line in enumerate(lines, start=1):
            if not _INCLUDE_PREFIX.match(line):
                continue
            match = _LITERAL_INCLUDE.match(line)
            location = (
                f"{_relative_to_root(resolved_source, shader_root)}:"
                f"{line_number}"
            )
            if not match:
                errors.append(
                    f"{location}: include must use a literal relative path"
                )
                continue
            include_text = match.group(1)
            include_path = Path(include_text)
            if include_path.is_absolute() or "://" in include_text:
                errors.append(
                    f"{location}: include must be relative: {include_text}"
                )
                continue
            resolved_include = (resolved_source.parent / include_path).resolve()
            try:
                resolved_include.relative_to(shader_root)
            except ValueError:
                errors.append(
                    f"{location}: include escapes shader root: {include_text}"
                )
                continue
            if not resolved_include.is_file():
                errors.append(
                    f"{location}: missing include: {include_text}"
                )
                continue
            if resolved_include != source_path.resolve():
                dependencies.add(resolved_include)
            scan(resolved_include)

    scan(source_path)
    return sorted(dependencies), errors


def _dependency_records(
    source_path: Path, shader_root: Path
) -> tuple[list[dict[str, object]], list[str]]:
    dependencies, errors = _source_dependencies(source_path, shader_root)
    records = []
    for path in dependencies:
        source_hash, source_size = _source_fingerprint(path)
        records.append({
            "path": _relative_to_root(path, shader_root),
            "sha256": source_hash,
            "size_bytes": source_size,
        })
    return records, errors


def build_manifest(shader_root: Path) -> tuple[dict[str, object], list[str]]:
    shader_root = shader_root.resolve()
    artifacts: list[dict[str, object]] = []
    errors: list[str] = []

    if not shader_root.is_dir():
        return {}, [f"shader root is not a directory: {shader_root}"]

    for source_path in _shader_sources(shader_root):
        artifact_path = _artifact_path_for_source(source_path)
        if not artifact_path.is_file():
            errors.append(
                "missing shader artifact: "
                f"{_relative_to_root(artifact_path, shader_root)}"
            )
            continue
        dependencies, dependency_errors = _dependency_records(
            source_path, shader_root
        )
        errors.extend(dependency_errors)
        source_hash, source_size = _source_fingerprint(source_path)
        artifacts.append({
            "source": _relative_to_root(source_path, shader_root),
            "entry_point": DEFAULT_ENTRY_POINT,
            "target": DEFAULT_TARGET,
            "artifact": _relative_to_root(artifact_path, shader_root),
            "source_sha256": source_hash,
            "source_size_bytes": source_size,
            "artifact_sha256": _sha256_file(artifact_path),
            "artifact_size_bytes": artifact_path.stat().st_size,
            "dependencies": dependencies,
        })

    manifest: dict[str, object] = {
        "schema_version": MANIFEST_SCHEMA_VERSION,
        "shader_root": "engine/shaders",
        "default_entry_point": DEFAULT_ENTRY_POINT,
        "artifacts": artifacts,
    }
    return manifest, errors


def write_manifest(manifest_path: Path, manifest: dict[str, object]) -> None:
    manifest_path.parent.mkdir(parents=True, exist_ok=True)
    text = json.dumps(manifest, indent=2, sort_keys=True)
    manifest_path.write_text(text + "\n", encoding="utf-8")


def _load_manifest(manifest_path: Path) -> tuple[dict[str, object], list[str]]:
    try:
        data = json.loads(manifest_path.read_text(encoding="utf-8"))
    except OSError as exc:
        return {}, [f"cannot read manifest: {exc}"]
    except json.JSONDecodeError as exc:
        return {}, [f"invalid manifest JSON: {exc}"]
    if not isinstance(data, dict):
        return {}, ["manifest root must be an object"]
    return data, []


def _manifest_entries(
    manifest: dict[str, object],
) -> tuple[dict[str, dict[str, object]], list[str]]:
    entries = manifest.get("artifacts")
    if not isinstance(entries, list):
        return {}, ["manifest artifacts must be an array"]

    by_source: dict[str, dict[str, object]] = {}
    errors: list[str] = []
    for index, entry in enumerate(entries):
        if not isinstance(entry, dict):
            errors.append(f"manifest artifact {index} must be an object")
            continue
        source = entry.get("source")
        if not isinstance(source, str) or not source:
            errors.append(f"manifest artifact {index} has invalid source")
            continue
        if source in by_source:
            errors.append(f"duplicate manifest source: {source}")
            continue
        by_source[source] = entry
    return by_source, errors


def _expected_artifact_paths(shader_root: Path) -> set[str]:
    return {
        _relative_to_root(_artifact_path_for_source(source_path), shader_root)
        for source_path in _shader_sources(shader_root)
    }


def validate_manifest(
    shader_root: Path, manifest_path: Path
) -> tuple[dict[str, object], list[str]]:
    shader_root = shader_root.resolve()
    manifest, errors = _load_manifest(manifest_path)
    if errors:
        return {}, errors
    if manifest.get("schema_version") != MANIFEST_SCHEMA_VERSION:
        errors.append(
            "unsupported manifest schema_version: "
            f"{manifest.get('schema_version')!r}"
        )
    if manifest.get("default_entry_point") != DEFAULT_ENTRY_POINT:
        errors.append(
            "unsupported manifest default_entry_point: "
            f"{manifest.get('default_entry_point')!r}"
        )

    by_source, entry_errors = _manifest_entries(manifest)
    errors.extend(entry_errors)
    expected_sources = {
        _relative_to_root(source_path, shader_root)
        for source_path in _shader_sources(shader_root)
    }
    manifest_sources = set(by_source)

    for source in sorted(expected_sources - manifest_sources):
        errors.append(f"manifest missing source: {source}")
    for source in sorted(manifest_sources - expected_sources):
        errors.append(f"manifest contains unknown source: {source}")

    expected_artifacts = _expected_artifact_paths(shader_root)
    actual_artifacts = {
        _relative_to_root(path, shader_root)
        for path in sorted(shader_root.rglob(f"*{DEFAULT_ARTIFACT_EXTENSION}"))
    }
    for artifact in sorted(actual_artifacts - expected_artifacts):
        errors.append(f"stale shader artifact without source: {artifact}")

    for source in sorted(expected_sources & manifest_sources):
        entry = by_source[source]
        source_path = shader_root / source
        artifact_path = _artifact_path_for_source(source_path)
        artifact = _relative_to_root(artifact_path, shader_root)

        if entry.get("entry_point") != DEFAULT_ENTRY_POINT:
            errors.append(f"{source}: entry_point must be {DEFAULT_ENTRY_POINT}")
        if entry.get("target") != DEFAULT_TARGET:
            errors.append(f"{source}: target must be {DEFAULT_TARGET}")
        if entry.get("artifact") != artifact:
            errors.append(
                f"{source}: artifact mismatch "
                f"{entry.get('artifact')!r} != {artifact!r}"
            )
            continue
        if not artifact_path.is_file():
            errors.append(f"{source}: missing artifact {artifact}")
            continue

        source_hash, source_size = _source_fingerprint(source_path)
        expected_values = {
            "source_sha256": source_hash,
            "source_size_bytes": source_size,
            "artifact_sha256": _sha256_file(artifact_path),
            "artifact_size_bytes": artifact_path.stat().st_size,
        }
        for key, expected_value in expected_values.items():
            if entry.get(key) != expected_value:
                errors.append(
                    f"{source}: {key} mismatch "
                    f"{entry.get(key)!r} != {expected_value!r}"
                )
        expected_dependencies, dependency_errors = _dependency_records(
            source_path, shader_root
        )
        errors.extend(dependency_errors)
        if entry.get("dependencies") != expected_dependencies:
            errors.append(
                f"{source}: dependencies mismatch "
                f"{entry.get('dependencies')!r} != {expected_dependencies!r}"
            )

    summary: dict[str, object] = {
        "manifest": str(manifest_path),
        "shader_root": str(shader_root),
        "schema_version": manifest.get("schema_version"),
        "shader_count": len(expected_sources),
        "artifact_count": len(expected_artifacts),
    }
    return summary, errors


def run_self_test() -> int:
    with tempfile.TemporaryDirectory() as temp_dir:
        root = Path(temp_dir) / "shaders"
        (root / "nested").mkdir(parents=True)
        (root / "shader.slang").write_text("float4 main() { return 1; }\n")
        (root / "shared.slangh").write_text(
            "float4 Shared() { return 1; }\n"
        )
        (root / "shader.slang").write_text(
            '#include "shared.slangh"\n'
            "float4 main() { return Shared(); }\n"
        )
        (root / "shader.spv").write_bytes(b"spv-a")
        (root / "nested" / "other.slang").write_text(
            "float4 main() { return 0; }\n")
        (root / "nested" / "other.spv").write_bytes(b"spv-b")
        manifest_path = root / "shader_artifacts.json"

        manifest, errors = build_manifest(root)
        if errors or len(manifest.get("artifacts", [])) != 2:
            print("self-test failed: build manifest", file=sys.stderr)
            return 1
        write_manifest(manifest_path, manifest)
        _, errors = validate_manifest(root, manifest_path)
        if errors:
            print("self-test failed: validate manifest", file=sys.stderr)
            return 1

        (root / "shared.slangh").write_text(
            "float4 Shared() { return 2; }\n"
        )
        _, errors = validate_manifest(root, manifest_path)
        if not any("dependencies mismatch" in error for error in errors):
            print("self-test failed: detect changed dependency",
                  file=sys.stderr)
            return 1

        manifest, errors = build_manifest(root)
        if errors:
            print("self-test failed: rebuild dependency manifest",
                  file=sys.stderr)
            return 1
        write_manifest(manifest_path, manifest)

        (root / "shader.spv").write_bytes(b"changed")
        _, errors = validate_manifest(root, manifest_path)
        if not errors:
            print("self-test failed: detect changed artifact",
                  file=sys.stderr)
            return 1

        manifest, errors = build_manifest(root)
        if errors:
            print("self-test failed: rebuild manifest", file=sys.stderr)
            return 1
        write_manifest(manifest_path, manifest)
        (root / "stale.spv").write_bytes(b"stale")
        _, errors = validate_manifest(root, manifest_path)
        if not any("stale shader artifact" in error for error in errors):
            print("self-test failed: detect stale artifact", file=sys.stderr)
            return 1

    print("self-test passed")
    return 0


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Generate and validate Leisure shader artifact manifests."
    )
    parser.add_argument(
        "--shader-root",
        default=str(_repo_root() / "engine" / "shaders"),
        help="shader source/artifact root to scan",
    )
    parser.add_argument(
        "--manifest",
        help=(
            "manifest path; defaults to "
            "<shader-root>/shader_artifacts.json"
        ),
    )
    parser.add_argument(
        "--write",
        action="store_true",
        help="write the current manifest after checking artifacts exist",
    )
    parser.add_argument(
        "--validate",
        action="store_true",
        help="validate the manifest against current shader files",
    )
    parser.add_argument(
        "--self-test",
        action="store_true",
        help="run an in-memory tool self-test",
    )
    args = parser.parse_args(argv)
    if args.self_test:
        return args
    if not args.write and not args.validate:
        parser.error("choose --write, --validate, or --self-test")
    return args


def main(argv: list[str]) -> int:
    args = parse_args(argv)
    if args.self_test:
        return run_self_test()

    shader_root = Path(args.shader_root).resolve()
    manifest_path = (
        Path(args.manifest).resolve()
        if args.manifest else shader_root / "shader_artifacts.json"
    )

    result: dict[str, object] = {
        "shader_root": str(shader_root),
        "manifest": str(manifest_path),
        "wrote_manifest": False,
        "validated_manifest": False,
    }
    errors: list[str] = []

    if args.write:
        manifest, build_errors = build_manifest(shader_root)
        errors.extend(build_errors)
        if not errors:
            write_manifest(manifest_path, manifest)
            result["wrote_manifest"] = True
            result["shader_count"] = len(manifest.get("artifacts", []))

    if args.validate and not errors:
        validation_summary, validation_errors = validate_manifest(
            shader_root, manifest_path)
        result.update(validation_summary)
        result["validated_manifest"] = True
        errors.extend(validation_errors)

    result["status"] = "pass" if not errors else "fail"
    if errors:
        result["errors"] = errors
    print(json.dumps(result, indent=2, sort_keys=True))
    return 0 if not errors else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
