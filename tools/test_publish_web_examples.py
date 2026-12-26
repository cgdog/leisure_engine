import json
from pathlib import Path
import tempfile
import unittest

import publish_web_examples


class PublishWebExamplesTests(unittest.TestCase):
    def test_collect_site_files_includes_complete_example_sidecars(self):
        with tempfile.TemporaryDirectory() as temporary:
            output = Path(temporary)
            for name in (
                "index.html",
                "primitives.html",
                "primitives.js",
                "primitives.wasm",
                "primitives.data",
                "events.html",
                "events.js",
                "events.wasm",
            ):
                (output / name).write_text(name, encoding="utf-8")

            files = publish_web_examples.collect_site_files(output)

            self.assertEqual(
                set(files),
                {
                    Path("index.html"),
                    Path("primitives.html"),
                    Path("primitives.js"),
                    Path("primitives.wasm"),
                    Path("primitives.data"),
                    Path("events.html"),
                    Path("events.js"),
                    Path("events.wasm"),
                },
            )

    def test_sync_replaces_managed_files_removes_stale_and_preserves_repo_files(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root / "source"
            destination = root / "leisure_engine_examples"
            source.mkdir()
            destination.mkdir()
            (destination / ".git").mkdir()
            (destination / "README.md").write_text("repository instructions", encoding="utf-8")
            (destination / "index.html").write_text("old catalog", encoding="utf-8")
            (destination / "old.wasm").write_text("old output", encoding="utf-8")
            (destination / publish_web_examples.MANIFEST_NAME).write_text(
                json.dumps({"version": 1, "files": ["index.html", "old.wasm"]}),
                encoding="utf-8",
            )
            (source / "index.html").write_text("new catalog", encoding="utf-8")
            (source / "app.js").write_text("new app", encoding="utf-8")

            publish_web_examples.sync_site(source, destination)

            self.assertEqual((destination / "index.html").read_text(encoding="utf-8"), "new catalog")
            self.assertEqual((destination / "app.js").read_text(encoding="utf-8"), "new app")
            self.assertFalse((destination / "old.wasm").exists())
            self.assertEqual(
                (destination / "README.md").read_text(encoding="utf-8"),
                "repository instructions",
            )
            self.assertTrue((destination / ".git").is_dir())
            manifest = json.loads(
                (destination / publish_web_examples.MANIFEST_NAME).read_text(encoding="utf-8")
            )
            self.assertEqual(manifest["files"], ["app.js", "index.html"])


if __name__ == "__main__":
    unittest.main()
