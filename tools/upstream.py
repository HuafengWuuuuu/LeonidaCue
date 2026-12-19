"""Read the official Simplified Chinese release locally. No network or uploads."""
from contextlib import contextmanager
import hashlib
import json
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory
from zipfile import ZipFile

import lc_paths as lc

# Release tag v1.2.0. Add new hashes only after checking the upstream schema.
PACK_SHA256 = "057d58271c8ad6238023e16859e32006e4b16476bc80e8ffaa6e5576deb315f6"
TABLES = ("music", "npc", "radio", "police_unified")


def verify(stream):
    if hashlib.file_digest(stream, "sha256").hexdigest() != PACK_SHA256:
        raise ValueError("Expected upstream v1.2.0 pack.zh-Hans.zip. Check the file and release.")


@contextmanager
def unpack(archive):
    with Path(archive).open("rb") as stream:
        verify(stream)
        stream.seek(0)
        lc.LOCAL.mkdir(exist_ok=True)
        with ZipFile(stream) as files, TemporaryDirectory(dir=lc.LOCAL, prefix="pack-") as tmp:
            meta = json.loads(files.read("zh-Hans/pack.json"))
            if meta.get("locale") != "zh-Hans" or meta.get("schema_version") != 1:
                raise ValueError("Unsupported subtitle pack")
            for name in TABLES:
                leaf = name + ".sqlite"
                with files.open("zh-Hans/" + leaf) as src, (Path(tmp) / leaf).open("xb") as dst:
                    shutil.copyfileobj(src, dst, 1024 * 1024)
            yield Path(tmp)


if __name__ == "__main__":
    import sys
    with Path(sys.argv[1]).open("rb") as source:
        verify(source)
