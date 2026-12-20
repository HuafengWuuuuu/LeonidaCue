"""Fetch the pinned public song metadata and create the local title table."""
from __future__ import annotations

import argparse
import hashlib
import json
import urllib.request
from pathlib import Path

from common import BUILD_DIR

URL = "https://raw.githubusercontent.com/liusihang/GTAVI-LocalizationPlus-Translations/d671aac3bab43d956263611add5200e161d666d8/catalog/music/resource.json"
RAW_SHA256 = "137f88507ba91d3563dea79c6917096987697e91ac80def18a6963cadeb8cbd4"
TABLE_SHA256 = "90fd77dfb034298e80750c9add182b80d29e3dab353168a18fb6d8214bae592b"


def make_table(raw: bytes) -> bytes:
    if hashlib.sha256(raw).hexdigest() != RAW_SHA256:
        raise RuntimeError("upstream song metadata hash does not match the pinned revision")
    root = json.loads(raw.decode("utf-8"))
    rows: list[str] = []
    for key, value in sorted(root["tracks"].items()):
        if len(key) != 8 or any(ch not in "0123456789abcdef" for ch in key):
            continue
        title = value["title"]
        if " — " not in title:
            continue
        rows.append(f"{key}\t{title.split(' — ', 1)[0].strip()}\n")
    table = "".join(rows).encode("utf-8")
    if hashlib.sha256(table).hexdigest() != TABLE_SHA256:
        raise RuntimeError("generated song title table hash does not match the pinned revision")
    return table


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", type=Path, help="Use a previously downloaded resource.json")
    parser.add_argument("--output", type=Path, default=BUILD_DIR / "song-titles.tsv")
    args = parser.parse_args()
    if args.input:
        raw = args.input.read_bytes()
    else:
        with urllib.request.urlopen(URL, timeout=20) as response:
            raw = response.read()
    table = make_table(raw)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    temporary = args.output.with_suffix(args.output.suffix + ".tmp")
    temporary.write_bytes(table)
    temporary.replace(args.output)
    print(f"Wrote {args.output} ({len(table)} bytes)")


if __name__ == "__main__":
    main()
