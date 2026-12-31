"""Run the updater against local files, with no release or network dependency."""
import os
from pathlib import Path
import subprocess
import tempfile
import time
import unittest


@unittest.skipUnless(os.name == "nt", "Windows installer")
class UpdateTest(unittest.TestCase):
    def test_self_update(self):
        root = Path(__file__).resolve().parents[2]
        csc = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
        with tempfile.TemporaryDirectory() as temp:
            exe = Path(temp) / "更新 安装器.exe"
            subprocess.run([
                str(csc), "/nologo", "/codepage:65001", "/main:TestUpdate",
                "/r:System.IO.Compression.dll", "/r:System.Web.Extensions.dll",
                "/r:System.Windows.Forms.dll", "/r:System.Drawing.dll", f"/out:{exe}",
                "/resource:"+str(root / "installer/files.txt")+",install-manifest",
                "/resource:"+str(root / "runtime/diagnostic.luau")+",file1",
                root / "src/catalog/TextFile.cs",
                *sorted((root / "installer").glob("*.cs")), root / "tests/TestUpdate.cs",
            ], check=True)
            subprocess.run([str(exe), "test"], check=True, timeout=20)
            marker = Path(str(exe)+".started")
            for _ in range(100):
                if marker.exists() and not list(exe.parent.glob("*.bak")):
                    break
                time.sleep(.1)
            self.assertRegex(marker.read_text(), r"^\d+\.\d+\.\d+$")
            self.assertFalse(list(exe.parent.glob("*.bak")))


if __name__ == "__main__":
    unittest.main()
