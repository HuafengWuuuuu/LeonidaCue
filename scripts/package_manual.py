"""Create the manual package from the exact staged release directory."""
from __future__ import annotations

import argparse
import shutil
from pathlib import Path

from common import PROJECT_ROOT


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=Path, default=PROJECT_ROOT / "build" / "app")
    parser.add_argument("--output", type=Path,
                        default=PROJECT_ROOT.with_name(PROJECT_ROOT.name + ".local") /
                        "release" / "LeonidaCue-manual.zip")
    args = parser.parse_args()
    source = args.source.resolve()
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
