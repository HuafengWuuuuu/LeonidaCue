"""Build the catalog helper used by the plugin and tests."""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

from common import BUILD_DIR, PROJECT_ROOT, find_csc, run_checked


def build_catalog(output: Path) -> None:
    output.mkdir(parents=True, exist_ok=True)
    sources = sorted((PROJECT_ROOT / "src/catalog").glob("*.cs"))
    if not sources:
        raise RuntimeError("No catalog C# sources found")
    run_checked([
        find_csc(), "/nologo", "/platform:x64", "/optimize+", "/codepage:65001",
        "/target:exe", "/r:System.Web.Extensions.dll", "/r:System.IO.Compression.dll",
        f"/out:{output / 'LeonidaCatalog.exe'}", *sources,
    ])


if __name__ == "__main__":
    try:
        argparse.ArgumentParser(description=__doc__).parse_args()
        build_catalog(BUILD_DIR)
    except (RuntimeError, OSError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        raise SystemExit(1)
