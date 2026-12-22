"""The two languages share one timestamp and audio ID."""
import importlib.util
from pathlib import Path
import sqlite3
import struct
import tempfile
import unittest


spec = importlib.util.spec_from_file_location("originals", Path(__file__).resolve().parents[2] / "scripts/originals.py")
originals = importlib.util.module_from_spec(spec)
spec.loader.exec_module(originals)


class TestOriginals(unittest.TestCase):
    def test_matching_rows_and_safe_fallback(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            for name, text in zip(("police_unified", "npc", "radio", "music"), ("one", "同", "", "dos")):
                db = sqlite3.connect(base / (name + ".sqlite"))
                db.execute("CREATE TABLE subtitle_cue(audio_id, a, b, zh, src)")
                db.execute("INSERT INTO subtitle_cue VALUES('A', 0, 1, '同', ?)", (text,))
                db.commit()
                db.close()
            catalog = base / "catalog.bin"
            data = b"A\0\0" + "同".encode("utf-8")
            catalog.write_bytes(struct.pack("<8sII", b"LC080v1", 1, 4) + bytes(80)
                                + struct.pack("<IIII", 0, 1000, 0, len(data)) * 4 + data)
            chinese = catalog.read_bytes()
            with self.assertRaises(ValueError):
                originals.verify(catalog, base)
            blob = chinese + b"onedos" + struct.pack("<7I8s", 0, 3, 3, 3, 6, 6, 4, b"LCORG02")
            catalog.write_bytes(blob)
            self.assertEqual(originals.verify(catalog, base), (2, 4))
            for pos in (len(chinese) - 1, len(chinese), len(chinese) + 10, len(blob) - 1):
                with self.subTest(position=pos):
                    corrupt = bytearray(blob)
                    corrupt[pos] ^= 1
                    catalog.write_bytes(corrupt)
                    with self.assertRaises(ValueError):
                        originals.verify(catalog, base)
                    self.assertEqual(catalog.read_bytes(), corrupt)
            self.assertFalse((base / "originals.bin").exists())
