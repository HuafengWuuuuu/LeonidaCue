"""Create the manual package from the exact staged release directory."""
from __future__ import annotations

import argparse
import tempfile
import zipfile
from pathlib import Path

from common import BUILD_DIR, PROJECT_ROOT, verify_release_catalog
from install_manifest import MANUAL, PACKAGE_FILES, PACKAGE_MANIFEST, PACKAGE_ROOT, package_manifest


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, help="Staged build or legacy build/app directory")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--layout", choices=("legacy", "package"), default="legacy")
    args = parser.parse_args()
    package = args.layout == "package"
    source = (args.source or (BUILD_DIR if package else PROJECT_ROOT / "build" / "app")).resolve()
    output = args.output or (PROJECT_ROOT.with_name(PROJECT_ROOT.name + ".local") / "release" /
                            ("LeonidaCue-vise-package.zip" if package else "LeonidaCue-manual.zip"))
    if package:
        entries = [(entry, flat) for entry, flat in PACKAGE_FILES if flat.source]
        manifest = package_manifest()
        if (source / PACKAGE_ROOT).is_dir():
            files = [(source / entry.destination, entry.destination) for entry, _ in entries]
            catalog = source / PACKAGE_ROOT / "LeonidaCue"
            if (source / PACKAGE_MANIFEST).read_bytes() != manifest:
                raise RuntimeError("staged package manifest does not match the project version")
            manifest = None
        else:
            files = [(source / flat.destination if entry.kind == "package" else entry.input_path(source),
                      entry.destination)
                     for entry, flat in entries if entry.destination != PACKAGE_MANIFEST]
            catalog = source / "plugins/LeonidaCue"
    else:
        files = [(source / entry.destination, entry.destination) for entry in MANUAL]
        catalog = source / "plugins/LeonidaCue"
        manifest = None
    for file, destination in files:
        if not file.is_file() or not file.stat().st_size:
            raise RuntimeError(f"missing or empty manual package file: {destination}")
    verify_release_catalog(catalog)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=output.parent, suffix=".tmp", delete=False) as file:
        temporary = Path(file.name)
    try:
        with zipfile.ZipFile(temporary, "w", compression=zipfile.ZIP_DEFLATED) as archive:
            for file, destination in files:
                archive.write(file, destination)
            if manifest is not None:
                archive.writestr(PACKAGE_MANIFEST, manifest)
        temporary.replace(output)
    finally:
        temporary.unlink(missing_ok=True)
    print(output)


if __name__ == "__main__":
    main()
