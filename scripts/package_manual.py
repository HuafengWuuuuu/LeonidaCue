"""Create the manual package from the exact staged release directory."""
from __future__ import annotations

import argparse
import tempfile
import zipfile
from pathlib import Path

from common import PROJECT_ROOT, verify_release_catalog
from install_manifest import MANUAL


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, default=PROJECT_ROOT / "build" / "app")
    parser.add_argument("--output", type=Path,
                        default=PROJECT_ROOT.with_name(PROJECT_ROOT.name + ".local") /
                        "release" / "LeonidaCue-manual.zip")
    args = parser.parse_args()
    source = args.source.resolve()
    for entry in MANUAL:
        file = source / entry.destination
        if not file.is_file() or not file.stat().st_size:
            raise RuntimeError(f"missing or empty manual package file: {entry.destination}")
    verify_release_catalog(source / "plugins/LeonidaCue")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=args.output.parent, suffix=".tmp", delete=False) as file:
        temporary = Path(file.name)
    try:
        with zipfile.ZipFile(temporary, "w", compression=zipfile.ZIP_DEFLATED) as archive:
            for entry in MANUAL:
                archive.write(source / entry.destination, entry.destination)
        temporary.replace(args.output)
    finally:
        temporary.unlink(missing_ok=True)
    print(args.output)


if __name__ == "__main__":
    main()
