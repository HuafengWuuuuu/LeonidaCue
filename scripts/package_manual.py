"""Create the manual package from the exact staged release directory."""
from __future__ import annotations

import argparse
import shutil
from pathlib import Path

from common import PROJECT_ROOT, sha256


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, default=PROJECT_ROOT / "build" / "app")
    parser.add_argument("--output", type=Path,
                        default=PROJECT_ROOT.with_name(PROJECT_ROOT.name + ".local") /
                        "release" / "LeonidaCue-manual.zip")
    args = parser.parse_args()
    source = args.source.resolve()
    plugin = source / "plugins/LeonidaCue"
    for name in ("手动安装说明.txt", "manual-install.en.txt", "scripts/diagnostic.luau", "plugins/LeonidaCue/LeonidaCue.ini",
                 "plugins/LeonidaCue/catalog.bin", "plugins/LeonidaCue/catalog.version"):
        if not (source / name).is_file() or not (source / name).stat().st_size:
            raise RuntimeError(f"missing or empty manual package file: {name}")
    fields = (plugin / "catalog.version").read_text(encoding="utf-8").split()
    if len(fields) != 3 or fields[2].upper() != sha256(plugin / "catalog.bin"):
        raise RuntimeError("staged catalog does not match catalog.version")
    if not (source / "plugins/LeonidaAudioBridge.asi").is_file():
        raise RuntimeError(f"missing staged plugin: {source}")
    if not (source / "plugins/LeonidaCue/song-titles.tsv").is_file():
        raise RuntimeError("staged package is missing song-titles.tsv")
    if not (source / "plugins/LeonidaCue/fonts/NotoSansSC-Regular.otf").is_file():
        raise RuntimeError("staged package is missing the bundled Noto Sans SC font")
    if not (source / "plugins/LeonidaCue/fonts/NotoSansSC-OFL.txt").is_file():
        raise RuntimeError("staged package is missing the Noto Sans SC license")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    stem = args.output.with_suffix("")
    archive = Path(shutil.make_archive(str(stem), "zip", root_dir=source))
    if archive != args.output:
        archive.replace(args.output)
    print(args.output)


if __name__ == "__main__":
    main()
