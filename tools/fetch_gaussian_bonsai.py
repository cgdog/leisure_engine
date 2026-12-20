"""Fetch the pinned, external Bonsai test asset; never invoked by CMake.

Source: https://huggingface.co/datasets/Kyungwan/3dgs-svraster-demo
The publisher labels demo artifacts Apache-2.0; original scene: Mip-NeRF 360.
Keep this research/demo asset out of commercial game packages pending a rights
review of the original scene. The engine has no Python runtime dependency.
"""
import argparse
import hashlib
from pathlib import Path
import shutil
import tempfile
import urllib.request

REVISION = "890ff59c837898aa0e9c73c9ab655126d7c19d7a"
BASE = f"https://huggingface.co/datasets/Kyungwan/3dgs-svraster-demo/resolve/{REVISION}"
SHA256 = "75fa3b54517654551df7faf25f776bf7d967636e41b307e7258b722eb3c0fe0f"
ASSET_PATH = Path("resources/game/gaussian_splatting/bonsai.ply")
SIDECARS = (("README.md", "SOURCE-README.md"),
            ("scenes/bonsai/alignment.runtime.json", "bonsai-alignment.json"))


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def has_example(directory):
    return any((directory / name).is_file()
               for name in ("gaussian_splatting_bonsai.exe", "gaussian_splatting_bonsai"))


def default_targets(root):
    """Find built examples, including VSCode presets and multi-config outputs."""
    root = root.resolve()
    if has_example(root):
        return [root / ASSET_PATH]  # Installed package.
    directories = set()
    for cache in (root / "build").rglob("CMakeCache.txt"):
        values = {}
        for line in cache.read_text(encoding="utf-8", errors="replace").splitlines():
            key, separator, value = line.partition("=")
            if separator and ":" in key and not line.startswith(("#", "//")):
                values[key.split(":", 1)[0]] = value
        source = values.get("CMAKE_HOME_DIRECTORY")
        # Ignore dependency/test fixture caches and packaged copies in build/.
        if not source or Path(source).resolve() != root:
            continue
        binary_dir = cache.parent / "bin"
        configurations = values.get("CMAKE_CONFIGURATION_TYPES", "").split(";")
        for configuration in configurations:
            directory = binary_dir / configuration
            if has_example(directory):
                directories.add(directory.resolve())
    if directories:
        return [directory / ASSET_PATH for directory in sorted(directories)]
    # Preserve the conventional destination before an example has been built.
    binary_dir = root / "build/bin/Debug"
    if not binary_dir.is_dir():
        binary_dir = root / "build/bin"
    return [binary_dir / ASSET_PATH]


def valid_asset(path):
    return path.is_file() and digest(path) == SHA256


def repository_cache(root):
    """Keep downloaded assets outside configuration-specific build directories."""
    return root.resolve() / ".cache/gaussian_splatting" / REVISION / "bonsai.ply"


def fetch_assets(targets, candidates):
    """Download once or reuse a verified local asset, then stage each runtime."""
    source = next((path for path in dict.fromkeys([*targets, *candidates])
                   if valid_asset(path)), None)
    for target in targets:
        target.parent.mkdir(parents=True, exist_ok=True)
        if target != source and not valid_asset(target):
            with tempfile.NamedTemporaryFile(dir=target.parent, prefix="bonsai-",
                                             suffix=".download", delete=False) as file:
                temporary = Path(file.name)
            try:
                if source:
                    print(f"Reusing verified Bonsai: {source}", flush=True)
                    shutil.copyfile(source, temporary)
                else:
                    print("Downloading pinned Bonsai PLY (160 MiB)...", flush=True)
                    urllib.request.urlretrieve(BASE + "/scenes/bonsai/3dgs.ply", temporary)
                if not valid_asset(temporary):
                    raise SystemExit("Bonsai SHA256 mismatch; destination was not replaced")
                temporary.replace(target)
            finally:
                temporary.unlink(missing_ok=True)
        for remote, name in SIDECARS:
            destination = target.parent / name
            if not destination.exists():
                cached = source.parent / name if source else None
                if cached and cached.is_file():
                    shutil.copyfile(cached, destination)
                else:
                    urllib.request.urlretrieve(BASE + "/" + remote, destination)
        source = target
        print(f"Ready: {target}")
    print(f"Bonsai: 677,588 SH3 Gaussians, SHA256 {SHA256}")


def fetch_for_root(root, output=None):
    root = root.resolve()
    candidates = default_targets(root)
    targets = [output.resolve()] if output else candidates
    if not has_example(root):
        # Seed once, including when migrating a verified asset from an old Debug
        # output. Future configurations stage this cache locally during builds.
        cached = repository_cache(root)
        targets = list(dict.fromkeys([cached, *targets]))
        candidates = [cached, *candidates]
    fetch_assets(targets, candidates)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path,
                        help="Exact PLY destination; otherwise stage every built example under build/.")
    args = parser.parse_args()
    fetch_for_root(Path(__file__).resolve().parents[1], args.output)


if __name__ == "__main__":
    main()
