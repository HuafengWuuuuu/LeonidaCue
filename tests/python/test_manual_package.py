"""Exercise the manual ZIP contract without private release inputs."""
import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import zipfile


ROOT = Path(__file__).resolve().parents[2]


class ManualPackage(unittest.TestCase):
    def test_manual_contents_and_catalog_pair(self):
        with tempfile.TemporaryDirectory() as temp:
            source = Path(temp) / "app"
            mod = source / "plugins/LeonidaCue"
            archive = Path(temp) / "manual.zip"
            for name in ("plugins/LeonidaAudioBridge.asi", "scripts/diagnostic.luau",
                         "plugins/LeonidaCue/LeonidaCue.ini", "plugins/LeonidaCue/song-titles.tsv",
                         "plugins/LeonidaCue/fonts/NotoSansSC-Regular.otf",
                         "plugins/LeonidaCue/fonts/NotoSansSC-OFL.txt"):
                file = source / name
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_bytes(b"fixture")

            def package():
                return subprocess.run([sys.executable, ROOT / "scripts/package_manual.py",
                                       "--source", source, "--output", archive], capture_output=True)

            self.assertNotEqual(package().returncode, 0)
            guide = (ROOT / "docs/manual-install.txt").read_bytes()
            (source / "手动安装说明.txt").write_bytes(guide)
            self.assertNotEqual(package().returncode, 0)
            english = (ROOT / "docs/manual-install.en.txt").read_bytes()
            (mod / "catalog.bin").write_bytes(b"fixture")
            stamp = mod / "catalog.version"
            stamp.write_text("profile version wrong", encoding="ascii")
            self.assertNotEqual(package().returncode, 0)
            self.assertFalse(archive.exists())
            stamp.write_text("profile version " + hashlib.sha256(b"fixture").hexdigest(), encoding="ascii")
            self.assertNotEqual(package().returncode, 0)
            (source / "manual-install.en.txt").write_bytes(english)
            self.assertNotEqual(package().returncode, 0)  # Correct hash, no bilingual data.
            prefix = (struct.pack("<8sII", b"LC080v1", 1, 1) + bytes(80)
                      + struct.pack("<4I", 0, 1000, 0, 4) + b"A\0\0B")
            catalog = prefix + b"C" + struct.pack("<4I8s", 0, 1, 1, 1, b"LCORG02")
            (mod / "catalog.bin").write_bytes(catalog)
            stamp.write_text("profile version " + hashlib.sha256(catalog).hexdigest(), encoding="ascii")
            result = package()
            self.assertEqual(result.returncode, 0, result.stderr)
            with zipfile.ZipFile(archive) as z:
                self.assertEqual(z.read("手动安装说明.txt"), guide)
                self.assertEqual(z.read("manual-install.en.txt"), english)
                for token in ("PanelHotkey=Equals", "Ctrl+F11", "catalog.version", "Custom8.ttf"):
                    for document in (guide, english):
                        self.assertIn(token, document.decode("utf-8"))
                self.assertEqual(z.read("plugins/LeonidaCue/catalog.bin"), catalog)
                self.assertEqual(z.read("plugins/LeonidaCue/catalog.version"), stamp.read_bytes())
