"""Fetch the pinned, external Bonsai test asset; never invoked by CMake.

Source: https://huggingface.co/datasets/Kyungwan/3dgs-svraster-demo
The publisher labels demo artifacts Apache-2.0; original scene: Mip-NeRF 360.
Keep this research/demo asset out of commercial game packages pending a rights
review of the original scene. The engine has no Python runtime dependency.
"""
import argparse
import hashlib
from pathlib import Path
import urllib.request

REVISION = "890ff59c837898aa0e9c73c9ab655126d7c19d7a"
BASE = f"https://huggingface.co/datasets/Kyungwan/3dgs-svraster-demo/resolve/{REVISION}"
SHA256 = "75fa3b54517654551df7faf25f776bf7d967636e41b307e7258b722eb3c0fe0f"


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    root = Path(__file__).resolve().parents[1]
    if (root / "gaussian_splatting.exe").exists() or (root / "gaussian_splatting").exists():
        binary_dir = root  # Installed package.
    else:
        binary_dir = root / "build/bin/Debug" if (root / "build/bin/Debug").exists() else root / "build/bin"
    parser.add_argument("--output", type=Path, default=binary_dir / "resources/game/gaussian_splatting/bonsai.ply")
    args = parser.parse_args()
    target = args.output.resolve()
    target.parent.mkdir(parents=True, exist_ok=True)
    if not target.exists() or digest(target) != SHA256:
        print("Downloading pinned Bonsai PLY (160 MiB)...", flush=True)
        temporary = target.with_suffix(".ply.download")
        urllib.request.urlretrieve(BASE + "/scenes/bonsai/3dgs.ply", temporary)
        if digest(temporary) != SHA256:
            raise SystemExit(f"Hash mismatch; left {temporary} for inspection")
        temporary.replace(target)
    for source, name in [("README.md", "SOURCE-README.md"), ("scenes/bonsai/alignment.runtime.json", "bonsai-alignment.json")]:
        if not (target.parent / name).exists():
            urllib.request.urlretrieve(BASE + "/" + source, target.parent / name)
    print(f"Bonsai: 677,588 SH3 Gaussians, SHA256 {SHA256}\n{target}")


if __name__ == "__main__":
    main()
