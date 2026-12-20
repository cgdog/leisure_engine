"""Offline regression tests for Bonsai runtime discovery and verified staging."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import fetch_gaussian_bonsai as fetch

PINNED_SHA256 = fetch.SHA256
PROJECT_ROOT = Path(__file__).resolve().parents[1]


class BonsaiStagingTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name) / "repo 高斯 space"
        self.root.mkdir()
        self.payload = b"test Gaussian PLY payload"
        checksum = patch.object(fetch, "SHA256", hashlib.sha256(self.payload).hexdigest())
        checksum.start()
        self.addCleanup(checksum.stop)

    def build(self, relative, configuration="Debug", source=None):
        directory = self.root / relative
        directory.mkdir(parents=True)
        (directory / "CMakeCache.txt").write_text(
            f"CMAKE_HOME_DIRECTORY:INTERNAL={source or self.root}\n"
            f"CMAKE_CONFIGURATION_TYPES:STRING={configuration}\n", encoding="utf-8")
        binary_dir = directory / "bin" / configuration
        binary_dir.mkdir(parents=True)
        (binary_dir / "gaussian_splatting_bonsai.exe").touch()
        return binary_dir / fetch.ASSET_PATH

    def seed(self, target):
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(self.payload)
        for _, name in fetch.SIDECARS:
            (target.parent / name).write_text(name, encoding="utf-8")

    def test_discovers_legacy_preset_release_and_single_config(self):
        targets = [self.build("build"),
                   self.build("build/presets/dev-windows-d3d12"),
                   self.build("build/release", "Release"),
                   self.build("build/ninja", "")]
        self.build("build/dependency", source=self.root / "third_party")
        staged = self.root / "build/_CPack_Packages/package"
        staged.mkdir(parents=True)
        (staged / "gaussian_splatting_bonsai.exe").touch()
        self.assertCountEqual(fetch.default_targets(self.root),
                              [target.resolve() for target in targets])

    def test_installed_package_and_unbuilt_fallback(self):
        self.assertEqual(fetch.default_targets(self.root),
                         [(self.root / "build/bin" / fetch.ASSET_PATH).resolve()])
        (self.root / "build/bin/Debug").mkdir(parents=True)
        self.assertEqual(fetch.default_targets(self.root),
                         [(self.root / "build/bin/Debug" / fetch.ASSET_PATH).resolve()])
        (self.root / "gaussian_splatting_bonsai").touch()
        self.assertEqual(fetch.default_targets(self.root),
                         [(self.root / fetch.ASSET_PATH).resolve()])

    def test_synthetic_executable_does_not_request_bonsai_staging(self):
        (self.root / "gaussian_splatting_synthetic.exe").touch()
        self.assertFalse(fetch.has_example(self.root))
        bonsai = self.build("build/presets/bonsai", "Release")
        self.assertEqual(fetch.default_targets(self.root), [bonsai.resolve()])

    def test_preset_reuses_existing_asset_without_network(self):
        legacy = self.build("build")
        preset = self.build("build/presets/dev-windows-d3d12")
        self.seed(legacy)
        with patch.object(fetch.urllib.request, "urlretrieve") as download:
            fetch.fetch_assets(fetch.default_targets(self.root), [])
            download.assert_not_called()
        self.assertEqual(preset.read_bytes(), self.payload)
        for _, name in fetch.SIDECARS:
            self.assertEqual((preset.parent / name).read_text(encoding="utf-8"), name)

    def test_explicit_destination_reuses_cache_and_leaves_other_targets_alone(self):
        legacy = self.build("build")
        untouched = self.build("build/presets/dev-windows-d3d12")
        explicit = self.root / "custom 高斯" / fetch.ASSET_PATH
        self.seed(legacy)
        with patch.object(fetch.urllib.request, "urlretrieve") as download:
            fetch.fetch_assets([explicit], fetch.default_targets(self.root))
            download.assert_not_called()
        self.assertEqual(explicit.read_bytes(), self.payload)
        self.assertFalse(untouched.exists())

    def test_one_download_populates_multiple_targets_and_repeat_is_offline(self):
        targets = [self.build("build"), self.build("build/presets/dev-windows-d3d12")]

        def download(url, destination):
            Path(destination).write_bytes(self.payload if url.endswith("3dgs.ply") else b"metadata")

        with patch.object(fetch.urllib.request, "urlretrieve", side_effect=download) as network:
            fetch.fetch_assets(targets, [])
            self.assertEqual(network.call_count, 3)  # PLY and two metadata files, once.
        with patch.object(fetch.urllib.request, "urlretrieve") as network:
            fetch.fetch_assets(targets, [])
            network.assert_not_called()
        for target in targets:
            self.assertEqual(target.read_bytes(), self.payload)

    def test_bad_download_preserves_destination_and_cleans_temporary(self):
        target = self.build("build")
        target.parent.mkdir(parents=True)
        target.write_bytes(b"old asset")
        with patch.object(fetch.urllib.request, "urlretrieve",
                          side_effect=lambda url, path: Path(path).write_bytes(b"bad download")):
            with self.assertRaises(SystemExit):
                fetch.fetch_assets([target], [])
        self.assertEqual(target.read_bytes(), b"old asset")
        self.assertEqual(list(target.parent.glob("*.download")), [])

    def stage_with_cmake(self, target):
        cmake = shutil.which("cmake")
        if not cmake:
            self.skipTest("CMake is required to validate build-time staging")
        return subprocess.run([
            cmake,
            f"-DBONSAI_CACHE_DIR={fetch.repository_cache(self.root).parent}",
            f"-DBONSAI_OUTPUT_DIR={target.parent}",
            f"-DBONSAI_SHA256={fetch.SHA256}",
            "-P", str(PROJECT_ROOT / "cmake/StageGaussianBonsai.cmake"),
        ], capture_output=True, check=True)

    def test_new_release_build_uses_cache_without_rerunning_downloader(self):
        debug = self.build("build/presets/dev-windows-d3d12")
        self.seed(debug)
        with patch.object(fetch.urllib.request, "urlretrieve") as network:
            fetch.fetch_for_root(self.root)
            network.assert_not_called()
        self.assertEqual(fetch.repository_cache(self.root).read_bytes(), self.payload)
        # This configuration did not exist when the download command ran.
        release = self.root / "build/presets/release-windows-d3d12/bin/Release" / fetch.ASSET_PATH
        self.assertFalse(release.exists())
        self.stage_with_cmake(release)
        self.assertEqual(release.read_bytes(), self.payload)
        for _, name in fetch.SIDECARS:
            self.assertTrue((release.parent / name).is_file())
        os.utime(release, (1, 1))
        before = release.stat().st_mtime_ns
        self.stage_with_cmake(release)
        self.assertEqual(release.stat().st_mtime_ns, before)

    def test_build_without_optional_cache_does_not_create_asset(self):
        target = self.root / "fresh/bin/Release" / fetch.ASSET_PATH
        self.stage_with_cmake(target)
        self.assertFalse(target.exists())

    def test_build_rejects_corrupt_cache_and_preserves_existing_asset(self):
        cached = fetch.repository_cache(self.root)
        self.seed(cached)
        cached.write_bytes(b"corrupted cache")
        target = self.root / "fresh/bin/Release" / fetch.ASSET_PATH
        self.seed(target)
        result = self.stage_with_cmake(target)
        self.assertIn(b"Ignoring invalid Bonsai cache", result.stderr)
        self.assertEqual(target.read_bytes(), self.payload)

    def test_package_fetch_does_not_create_repository_cache(self):
        (self.root / "gaussian_splatting_bonsai.exe").touch()
        target = self.root / fetch.ASSET_PATH
        self.seed(target)
        with patch.object(fetch.urllib.request, "urlretrieve") as network:
            fetch.fetch_for_root(self.root)
            network.assert_not_called()
        self.assertFalse(fetch.repository_cache(self.root).exists())

    def test_build_staging_uses_downloader_revision_and_checksum(self):
        build_rules = (PROJECT_ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
        self.assertIn(f"/.cache/gaussian_splatting/{fetch.REVISION}", build_rules)
        self.assertIn(f"-DBONSAI_SHA256={PINNED_SHA256}", build_rules)


if __name__ == "__main__":
    unittest.main()
