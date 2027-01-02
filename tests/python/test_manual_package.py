"""Exercise the manual ZIP contract without private release inputs."""
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
import zipfile


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
from install_manifest import CATALOG_ASSET, CATALOG_MANIFEST, ENTRIES, MANUAL, PAYLOAD
import package_manual


class ManualPackage(unittest.TestCase):
    def test_manual_contents_and_catalog_pair(self):
        with tempfile.TemporaryDirectory() as temp:
            source = Path(temp) / "app"
            mod = source / "plugins/LeonidaCue"
            archive = Path(temp) / "manual-0.8.80"
            neighbor = Path(temp) / "manual-0.8.zip"
            neighbor.write_bytes(b"existing archive")
            for entry in MANUAL:
                if entry.destination in {"手动安装说明.txt", "manual-install.en.txt"}:
                    continue
                file = source / entry.destination
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_bytes(b"fixture")
            (source / "untracked.txt").write_bytes(b"outside the manifest")

            def package(*options):
                return subprocess.run([sys.executable, ROOT / "scripts/package_manual.py",
                                       "--source", source, "--output", archive, *options], capture_output=True)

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
            pack_hash = "a" * 64
            stamp.write_text(f"profile {pack_hash} " + hashlib.sha256(catalog).hexdigest(), encoding="ascii")
            result = package()
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(neighbor.read_bytes(), b"existing archive")
            with zipfile.ZipFile(archive) as z:
                self.assertEqual(z.namelist(), [entry.destination for entry in MANUAL])
                self.assertEqual(z.read("手动安装说明.txt"), guide)
                self.assertEqual(z.read("manual-install.en.txt"), english)
                for token in ("PanelHotkey=Equals", "Ctrl+F11", "catalog.version", "Custom8.ttf"):
                    for document in (guide, english):
                        self.assertIn(token, document.decode("utf-8"))
                self.assertEqual(z.read("plugins/LeonidaCue/catalog.bin"), catalog)
                self.assertEqual(z.read("plugins/LeonidaCue/catalog.version"), stamp.read_bytes())

            previous = archive.read_bytes()
            original_write = zipfile.ZipFile.write

            def broken_write(zip_file, *args):
                original_write(zip_file, *args)
                raise OSError("simulated zip error")

            with mock.patch.object(sys, "argv", ["package_manual", "--source", str(source),
                                                "--output", str(archive)]):
                with mock.patch.object(zipfile.ZipFile, "write", broken_write):
                    with self.assertRaisesRegex(OSError, "simulated zip error"):
                        package_manual.main()
            self.assertEqual(archive.read_bytes(), previous)
            self.assertEqual(list(Path(temp).glob("*.tmp")), [])

            result = package("--layout", "package")
            self.assertEqual(result.returncode, 0, result.stderr)
            version = (ROOT / "src/runtime_status_payload.hpp").read_text().split('bridgeVersion="')[1].split('"')[0]
            with zipfile.ZipFile(archive) as z:
                prefix = "packages/leonidacue/"
                self.assertEqual(json.loads(z.read(prefix + "vise.mod.json")), {
                    "schema": "vise.mod.v1", "id": "leonidacue", "name": "Leonida Cue",
                    "version": version, "entry": "scripts/diagnostic.luau",
                    "plugins": ["plugins/LeonidaAudioBridge.asi"],
                })
                for entry in MANUAL:
                    if entry.destination.startswith("plugins/LeonidaCue/"):
                        destination = entry.destination.removeprefix("plugins/")
                    elif entry.destination.startswith(("scripts/", "plugins/")):
                        destination = entry.destination
                    else:
                        continue
                    staged = source / entry.destination
                    if destination.endswith("/THIRD_PARTY_NOTICES.en.md"):
                        self.assertEqual(z.read(prefix + destination), (ROOT / entry.source).read_bytes())
                    else:
                        self.assertEqual(z.read(prefix + destination), staged.read_bytes())
                self.assertTrue(all(name.startswith(prefix) for name in z.namelist()))

            catalog_zip = Path(temp) / CATALOG_ASSET
            result = subprocess.run([sys.executable, ROOT / "scripts/package_manual.py",
                                     "--layout", "catalog", "--source", mod, "--output", catalog_zip],
                                    capture_output=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            detached = json.loads(catalog_zip.with_name(CATALOG_MANIFEST).read_bytes())
            raw_zip = catalog_zip.read_bytes()
            self.assertEqual(detached.pop("archive"), {
                "size": len(raw_zip), "sha256": hashlib.sha256(raw_zip).hexdigest(),
            })
            with zipfile.ZipFile(catalog_zip) as z:
                self.assertEqual(set(z.namelist()), {"catalog.bin", "catalog.version", CATALOG_MANIFEST})
                self.assertEqual(json.loads(z.read(CATALOG_MANIFEST)), detached)
                self.assertEqual(z.read("catalog.bin"), catalog)
                self.assertEqual(z.read("catalog.version"), stamp.read_bytes())
            self.assertEqual(detached["schema"], "leonida.catalog.v1")
            self.assertEqual(detached["language"], "zh-Hans")
            self.assertEqual(detached["assetName"], CATALOG_ASSET)
            self.assertEqual(detached["profile"], "profile")
            self.assertEqual(detached["packHash"], pack_hash)
            for key, data in (("catalog", catalog), ("versionFile", stamp.read_bytes())):
                self.assertEqual(detached[key], {"size": len(data), "sha256": hashlib.sha256(data).hexdigest()})

    def test_resource_order_keeps_existing_installer_ids(self):
        self.assertEqual([ENTRIES.index(entry) for entry in PAYLOAD if entry.kind != "package-payload"],
                         [1, 2, 3, 4, 5, 6, 9, 10, 26, 27, 28, 32])
        self.assertTrue(set(entry for entry in PAYLOAD if entry.kind != "package-payload").issubset(MANUAL))
