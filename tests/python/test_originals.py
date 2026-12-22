"""The optional local companion file must never cross catalog versions."""
import hashlib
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
            self.assertEqual(originals.build(catalog, base), (2, 4))
            output = base / "originals.bin"
            blob = output.read_bytes()
            self.assertEqual(blob[8:72], hashlib.sha256(catalog.read_bytes()).hexdigest().encode())
            self.assertEqual(struct.unpack_from("<6I", blob, 72), (4, 0, 3, 3, 3, 6))
            self.assertEqual(blob[96:], b"onedos")
            catalog.write_bytes(catalog.read_bytes()[:-1] + b"x")
            with self.assertRaises(ValueError):
                originals.build(catalog, base)
            self.assertEqual(output.read_bytes(), blob)
