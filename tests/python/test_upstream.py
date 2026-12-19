"""No bundled game resources or translated lines needed for these tests."""
import hashlib
import io
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile

import upstream


class ReleaseInputTests(unittest.TestCase):
    def test_corrupt_pack_rejected(self):
        with self.assertRaises(ValueError):
            upstream.verify(io.BytesIO(b"not a release"))

    def test_explicit_members_and_cleanup(self):
        with tempfile.TemporaryDirectory() as folder:
            local = Path(folder)
            archive = local / "test.zip"
            with ZipFile(archive, "w") as z:
                z.writestr("zh-Hans/pack.json", json.dumps(dict(schema_version=1, locale="zh-Hans")))
                z.writestr("zh-Hans/../unexpected", b"")
                for key in upstream.TABLES:
                    z.writestr(f"zh-Hans/{key}.sqlite", b"")
            digest = hashlib.sha256(archive.read_bytes()).hexdigest()
            with patch.object(upstream, "PACK_SHA256", digest), patch.object(upstream.lc, "LOCAL", local):
                with upstream.unpack(archive) as work:
                    self.assertEqual({p.stem for p in work.iterdir()}, set(upstream.TABLES))
                self.assertFalse(work.exists())
                self.assertEqual(list(local.iterdir()), [archive])
