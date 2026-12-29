"""Exercise USB firmware selection without a local NVIDIA download."""
import hashlib
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from make_usb_image import EXT4_SECTORS, gb203_bundle


class FirmwareBundleTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.stage = self.root / ".storage-test/nvref/gb203"
        self.files = {name: name.encode() for name in (
            "bootloader-570.144.bin", "fmc-570.144.bin", "gsp-570.144.bin", "LICENCE.nvidia")}
        self.manifest = self.root / "tools/gb203-570.144.sha256"
        self.manifest.parent.mkdir()
        self.manifest.write_text("".join(
            f"{hashlib.sha256(data).hexdigest()}  {name}\n" for name, data in self.files.items()))

    def stage_files(self):
        self.stage.mkdir(parents=True)
        for name, content in self.files.items():
            (self.stage / name).write_bytes(content)

    def test_without_download(self):
        self.assertIsNone(gb203_bundle(self.root, EXT4_SECTORS, required=False))
        with self.assertRaisesRegex(ValueError, "Missing RTX"):
            gb203_bundle(self.root, EXT4_SECTORS, required=True)

    def test_standard_and_small_roots(self):
        self.stage_files()
        self.assertIsNone(gb203_bundle(self.root, 192 * 2048, required=False))
        for required in (False, True):
            self.assertEqual(gb203_bundle(self.root, EXT4_SECTORS, required=required), self.files)

    def test_incomplete_or_corrupted_bundle(self):
        self.stage_files()
        (self.stage / "LICENCE.nvidia").unlink()
        with self.assertRaisesRegex(ValueError, "Missing RTX"):
            gb203_bundle(self.root, EXT4_SECTORS, required=False)
        (self.stage / "LICENCE.nvidia").write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "checksum mismatch"):
            gb203_bundle(self.root, EXT4_SECTORS, required=False)
        (self.stage / "gsp-570.144.bin").write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "gsp-570.144.bin"):
            gb203_bundle(self.root, EXT4_SECTORS, required=True)
        self.manifest.write_text("")
        with self.assertRaisesRegex(ValueError, "Invalid RTX"):
            gb203_bundle(self.root, EXT4_SECTORS, required=True)


if __name__ == "__main__":
    unittest.main()
