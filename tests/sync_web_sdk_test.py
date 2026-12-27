"""The browser client and both injection scripts must have the same owner."""

import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))

import sync_web_sdk as sdk


class WebSdkTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        for path in ("Resources/sdk", "ThirdParty/AuroraViewCore"):
            shutil.copytree(ROOT / path, self.root / path)
        self.bridge = self.root / "ThirdParty/AuroraViewCore"

    def test_current_pin_comes_from_web_sdk(self):
        pin = sdk.check(self.root)
        self.assertEqual(pin["repository"], sdk.REPOSITORY)
        self.assertEqual(pin["build"], "vx just build-all")

    def test_mixed_browser_and_bridge_revisions_are_refused(self):
        path = self.bridge / "manifest.json"
        manifest = json.loads(path.read_text())
        for key, value in (("repository", sdk.CORE_REPOSITORY), ("commit", "a" * 40)):
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, "same source"):
                sdk.write_manifest(path, dict(manifest, **{key: value}))
                sdk.check(self.root)

    def test_changed_bridge_and_license_are_refused(self):
        for name in (*sdk.CORE_FILES, "LICENSE"):
            path = self.bridge / name
            data = path.read_bytes()
            path.write_bytes(data + b"extra")
            with self.subTest(name=name), self.assertRaises(ValueError):
                sdk.check(self.root)
            path.write_bytes(data)


if __name__ == "__main__":
    unittest.main()
