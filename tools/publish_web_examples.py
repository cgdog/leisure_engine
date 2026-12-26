#!/usr/bin/env python3
"""Build Release WebGPU examples and sync them to the sibling Pages repository."""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path, PurePosixPath
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parent.parent
DEFAULT_BUILD_DIR = ROOT / "build" / "web-examples-release"
PUBLISH_REPOSITORY = ROOT.parent / "leisure_engine_examples"
MANIFEST_NAME = ".leisure-engine-web-examples.json"


def run(command: list[str], *, cwd: Path | None = None) -> None:
    if os.name == "nt":
        subprocess.run(subprocess.list2cmdline(command), cwd=cwd, shell=True, check=True)
    else:
        subprocess.run(command, cwd=cwd, check=True)


def require_command(name: str) -> str:
    executable = shutil.which(name)
    if executable is None:
        raise SystemExit(
            f"Required command '{name}' was not found on PATH. "
            "Activate the Emscripten SDK and ensure CMake, Ninja, and Git are installed."
        )
    return executable


def validate_publish_repository(destination: Path, git: str) -> None:
    if not destination.is_dir():
        raise SystemExit(
            f"Pages repository not found: {destination}\n"
            "Create leisure_engine_examples on GitHub and clone it as a sibling "
            "of leisure_engine before publishing."
        )
    result = subprocess.run(
        [git, "-C", str(destination), "rev-parse", "--show-toplevel"],
        check=False,
        capture_output=True,
        text=True,
    )
    if result.returncode != 0:
        raise SystemExit(f"Publish destination is not a Git repository: {destination}")
    git_root = Path(result.stdout.strip()).resolve()
    if os.path.normcase(str(git_root)) != os.path.normcase(str(destination.resolve())):
        raise SystemExit(
            f"Publish destination must be its own Git repository, not a subdirectory: {git_root}"
        )


def collect_site_files(build_output: Path) -> dict[Path, Path]:
    index = build_output / "index.html"
    if not index.is_file():
        raise SystemExit(f"Web example catalog was not generated: {index}")

    files = {Path("index.html"): index}
    for page in sorted(build_output.glob("*.html")):
        if page.name == "index.html" or not page.is_file():
            continue
        sidecars = sorted(
            sidecar
            for sidecar in build_output.glob(f"{page.stem}.*")
            if sidecar.is_file()
        )
        extensions = {sidecar.suffix.lower() for sidecar in sidecars}
        if page not in sidecars or ".js" not in extensions or ".wasm" not in extensions:
            raise SystemExit(
                f"Incomplete Web example output for {page.stem}: expected HTML, JS, and WASM"
            )
        for sidecar in sidecars:
            if sidecar.is_file():
                files[Path(sidecar.name)] = sidecar

    if len(files) == 1:
        raise SystemExit(f"No Web example pages were generated in {build_output}")
    return files


def read_previous_manifest(destination: Path) -> set[str]:
    manifest = destination / MANIFEST_NAME
    if manifest.is_symlink():
        raise SystemExit(f"Refusing to follow a publish manifest symlink: {manifest}")
    if not manifest.exists():
        return set()
    if not manifest.is_file():
        raise SystemExit(f"Publish manifest is not a file: {manifest}")
    try:
        data = json.loads(manifest.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise SystemExit(f"Cannot read publish manifest {manifest}: {error}") from error

    if not isinstance(data, dict) or data.get("version") != 1:
        raise SystemExit(f"Unsupported publish manifest version in {manifest}")
    entries = data.get("files")
    if not isinstance(entries, list) or any(not isinstance(item, str) for item in entries):
        raise SystemExit(f"Invalid managed file list in publish manifest: {manifest}")

    managed: set[str] = set()
    for item in entries:
        relative = PurePosixPath(item)
        if (
            relative.is_absolute()
            or len(relative.parts) != 1
            or ".." in relative.parts
            or relative.parts[0].casefold() == ".git"
            or "\\" in item
        ):
            raise SystemExit(f"Invalid path in publish manifest: {item!r}")
        managed.add(relative.as_posix())
    return managed


def sync_site(source: Path, destination: Path) -> None:
    destination.mkdir(parents=True, exist_ok=True)
    previous_files = read_previous_manifest(destination)
    current_files = {
        path.relative_to(source).as_posix()
        for path in source.rglob("*")
        if path.is_file()
    }

    for stale in sorted(previous_files - current_files):
        target = destination.joinpath(*PurePosixPath(stale).parts)
        if target.is_symlink() or target.is_file():
            target.unlink()
        elif target.exists():
            raise SystemExit(f"Refusing to remove non-file publish output: {target}")

    for relative in sorted(current_files):
        source_file = source.joinpath(*PurePosixPath(relative).parts)
        target = destination.joinpath(*PurePosixPath(relative).parts)
        if target.is_symlink():
            raise SystemExit(f"Refusing to overwrite a symlink in the publish repository: {target}")
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source_file, target)
        if target.suffix.lower() in {".data", ".wasm"}:
            # Refresh Git's cached stat data after binary attributes are applied.
            os.utime(target, None)

    manifest_data = {
        "version": 1,
        "files": sorted(current_files),
    }
    manifest = destination / MANIFEST_NAME
    temporary_manifest = destination / f"{MANIFEST_NAME}.tmp"
    temporary_manifest.write_text(
        json.dumps(manifest_data, indent=2) + "\n",
        encoding="utf-8",
    )
    temporary_manifest.replace(manifest)


def build_and_publish(build_dir: Path, jobs: int) -> None:
    emcmake = require_command("emcmake")
    cmake = require_command("cmake")
    require_command("ninja")
    git = require_command("git")
    destination = PUBLISH_REPOSITORY.resolve()
    validate_publish_repository(destination, git)

    build_dir = build_dir.resolve()
    run(
        [
            emcmake,
            cmake,
            "-S",
            str(ROOT),
            "-B",
            str(build_dir),
            "-G",
            "Ninja",
            "-DCMAKE_BUILD_TYPE=Release",
            "-DLEISURE_BUILD_EXAMPLES=ON",
            "-DLEISURE_BUILD_TESTS=OFF",
            "-DLEISURE_WEB_BONSAI_FILE=",
        ],
        cwd=ROOT,
    )
    run(
        [cmake, "--build", str(build_dir), "--config", "Release", "--parallel", str(jobs)],
        cwd=ROOT,
    )

    build_output = build_dir / "bin"
    generated_files = collect_site_files(build_output)
    with tempfile.TemporaryDirectory(prefix="leisure-web-examples-") as temporary:
        staged_site = Path(temporary)
        for relative, source in generated_files.items():
            shutil.copy2(source, staged_site / relative)
        (staged_site / ".nojekyll").write_text("", encoding="ascii")
        shutil.copy2(ROOT / "tools" / "web_examples.gitattributes", staged_site / ".gitattributes")
        sync_site(staged_site, destination)

    example_count = sum(path.suffix.lower() == ".html" for path in generated_files) - 1
    print(f"Published {example_count} WebGPU examples to {destination}")
    print("The .git directory and unmanaged repository files were preserved.")


def main() -> None:
    parser = argparse.ArgumentParser(
        description="Build Release WebGPU examples and update the sibling GitHub Pages repository."
    )
    parser.add_argument(
        "--build-dir",
        type=Path,
        default=DEFAULT_BUILD_DIR,
        help=f"dedicated CMake build directory (default: {DEFAULT_BUILD_DIR})",
    )
    parser.add_argument("--jobs", type=int, default=6, help="parallel build jobs (default: 6)")
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be at least 1")
    build_and_publish(args.build_dir, args.jobs)


if __name__ == "__main__":
    main()
