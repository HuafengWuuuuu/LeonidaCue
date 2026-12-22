"""Check a bilingual catalog against its source databases without writing any files."""
import argparse
import mmap
from pathlib import Path
import sqlite3
import struct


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


def verify(catalog, folder):
    with catalog.open("rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
        if len(data) < 32:
            raise ValueError("Truncated catalog")
        magic, entries, count = struct.unpack_from("<8sII", data)
        size, n, tag = struct.unpack_from("<II8s", data, len(data) - 16)
        rows = 16 + 80 * entries
        pool = rows + 16 * count
        offsets = len(data) - 16 - 4 * (count + 1)
        originals = offsets - size
        if (magic != b"LC080v1\0" or not entries or not count or pool >= originals
                or tag != b"LCORG02\0" or n != count):
            raise ValueError("Invalid bilingual catalog")
        total = index = written = 0
        for key, start, end, zh, raw in pairs(folder):
            if index >= count:
                raise ValueError("Extra source rows")
            a, b, off, length = struct.unpack_from("<IIII", data, rows + index * 16)
            if pool + off + length > originals:
                raise ValueError("Chinese text outside its pool")
            item = data[pool + off:pool + off + length].split(b"\0", 2)
            if len(item) != 3 or (a, b, item[0], item[2]) != (start, end, key, zh):
                raise ValueError(f"Source mismatch at cue {index}")
            x, y = struct.unpack_from("<II", data, offsets + 4 * index)
            if (x, y) != (written, written + len(raw)) or y > size or data[originals+x:originals+y] != raw:
                raise ValueError(f"Original mismatch at cue {index}")
            written = y
            total += bool(raw)
            index += 1
        if index != count or written != size:
            raise ValueError("Missing source rows or extra original text")
        return total, count


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("databases", type=Path)
    args = parser.parse_args()
    print("Distinct originals / total cues", verify(args.catalog, args.databases))
