"""Build an optional local-only original-text index from matching subtitle databases."""
import argparse
import hashlib
import mmap
from pathlib import Path
import sqlite3
import struct
import tempfile


def pairs(folder):
    for name in ("police_unified", "npc", "radio", "music"):
        path = folder / (name + ".sqlite")
        db = sqlite3.connect(path.resolve().as_uri() + "?mode=ro", uri=True)
        try:
            rows = db.execute("SELECT audio_id,a,b,zh,src FROM subtitle_cue ORDER BY audio_id,a,b,zh")
            for key, start, end, zh, src in rows:
                start, end = round(start * 1000), round(end * 1000)
                zh = (zh or "").strip()
                if not zh or end <= start:
                    continue
                src = " ".join((src or "").split())
                raw = src.encode("utf-8")
                if not src or src == " ".join(zh.split()) or b"\0" in raw or len(raw) > 4096:
                    raw = b""
                yield key.encode("utf-8"), start, end, zh.encode("utf-8"), raw
        finally:
            db.close()


def build(catalog, folder):
    dest = catalog.with_name("originals.bin")
    with catalog.open("rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
        magic, entries, count = struct.unpack_from("<8sII", data)
        rows = 16 + 80 * entries
        pool = rows + 16 * count
        if magic != b"LC080v1\0" or not count or pool >= len(data):
            raise ValueError("Invalid catalog")
        digest = hashlib.sha256(data).hexdigest().encode("ascii")
        # Build beside the target. A mismatch never replaces an existing index.
        with tempfile.TemporaryDirectory(dir=dest.parent) as temp:
            target = Path(temp) / dest.name
            offsets = bytearray(4 * (count + 1))
            index = total = written = 0
            with target.open("wb") as out:
                out.write(b"LCORG01\0" + digest + struct.pack("<I", count))
                out.seek(len(offsets), 1)
                for key, start, end, zh, raw in pairs(folder):
                    if index >= count:
                        raise ValueError("Extra source rows")
                    a, b, off, length = struct.unpack_from("<IIII", data, rows + index * 16)
                    item = data[pool + off:pool + off + length].split(b"\0", 2)
                    if len(item) != 3 or (a, b, item[0], item[2]) != (start, end, key, zh):
                        raise ValueError(f"Source mismatch at cue {index}")
                    out.write(raw)
                    written += len(raw)
                    total += bool(raw)
                    index += 1
                    struct.pack_into("<I", offsets, index * 4, written)
                if index != count:
                    raise ValueError("Missing source rows")
                out.seek(76)
                out.write(offsets)
            target.replace(dest)
        return total, count


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("databases", type=Path)
    args = parser.parse_args()
    print("Distinct originals / total cues", build(args.catalog, args.databases))
