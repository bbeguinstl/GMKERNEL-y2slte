import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


STAGER = Path(__file__).resolve().parents[1] / "stage-modules.py"


class StageModulesTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        root = Path(temporary.name)
        self.installed = root / "modules"
        self.installed.mkdir()
        self.listing = root / "r8s.modules"
        self.listing.write_text("wireless_driver\n")
        self.output = root / "android"
        for module in ("wireless-driver", "support", "after", "nested", "cifs", "gcm"):
            (self.installed / f"{module}.ko").write_bytes(b"fixture")
        (self.installed / "modules.dep").write_text(
            "wireless-driver.ko:\nsupport.ko: nested.ko\nafter.ko:\n"
            "nested.ko:\ncifs.ko:\ngcm.ko:\n"
        )
        (self.installed / "modules.builtin").write_text("")
        (self.installed / "modules.alias").write_text("")

    def stage(self, softdeps):
        (self.installed / "modules.softdep").write_text(softdeps)
        return subprocess.run(
            [sys.executable, str(STAGER), str(self.installed), str(self.listing), str(self.output)],
            capture_output=True,
            text=True,
            check=False,
        )

    def test_stages_selected_dependencies_with_unrelated_legacy_metadata(self):
        result = self.stage("softdep cifs gcm\nsoftdep wireless-driver pre: support post: after\n")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(
            {module.name for module in self.output.glob("*.ko")},
            {"wireless-driver.ko", "support.ko", "after.ko", "nested.ko"},
        )
        self.assertEqual(
            (self.output / "modules.softdep").read_text(),
            "softdep wireless_driver pre: support post: after\n",
        )

    def test_rejects_malformed_metadata_for_selected_module(self):
        result = self.stage("softdep wireless-driver support\n")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Invalid soft dependency: softdep wireless-driver support", result.stderr)
        self.assertFalse(self.output.exists())


if __name__ == "__main__":
    unittest.main()
