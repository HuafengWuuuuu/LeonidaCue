"""Generate and validate the local test catalog."""
from __future__ import annotations

import argparse
import json
import shutil
import sys
from pathlib import Path

from common import BUILD_DIR, configured_path, copy_atomic, load_config, run_checked, sha256
from helper import build_catalog


def resolve_game(config: dict) -> Path:
    if config.get("game"):
        return configured_path(config, "game")
    app = configured_path(config, "app")
    if not app:
        raise RuntimeError("Set game or app in paths.json")
    if (app / "larp.exe").is_file():
        folder = app.parent if app.name.lower() == "bin" else app
        with (folder / "game-dir.txt").open(encoding="utf-8-sig") as stream:
            return Path(stream.readline().strip().strip('"'))
    launcher = json.loads((app / "launcher-config.json").read_text(encoding="utf-8-sig"))
    return Path(launcher["paths"]["gameDir"])


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--pack", type=Path)
    args = parser.parse_args()
    config = load_config()
    pack = args.pack or configured_path(config, "pack")
    if not pack and config.get("app"):
        pack = Path(config["app"]) / "plugins/LeonidaCue/pack.zh-Hans.zip"
    if not pack or not pack.is_file():
        raise RuntimeError("Specify --pack with the original pack.zh-Hans.zip")
    game = resolve_game(config)
    if not (game / "audio.rpf").is_file():
        raise RuntimeError("Set game or app in paths.json")
    game = game.resolve()
    build_catalog(BUILD_DIR)
    stage = BUILD_DIR / "catalog-test/app"
    plugin = stage / "plugins/LeonidaCue"
    plugin.mkdir(parents=True, exist_ok=True)
    (stage / "launcher-config.json").write_text(
        json.dumps({"paths": {"gameDir": str(game)}}, ensure_ascii=False), encoding="utf-8")
    shutil.copy2(BUILD_DIR / "LeonidaCatalog.exe", plugin)
    shutil.copy2(pack, plugin / "pack.zh-Hans.zip")
    run_checked([plugin / "LeonidaCatalog.exe"], cwd=plugin)
    fields = (plugin / "catalog.version").read_text(encoding="utf-8").split()
    if len(fields) != 3 or fields[2].upper() != sha256(plugin / "catalog.bin"):
        raise RuntimeError("Catalog integrity check failed")
    for name in ("catalog.bin", "catalog.version"):
        copy_atomic(plugin / name, BUILD_DIR / name)
    print(f"Verified test index in {BUILD_DIR}")


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError, KeyError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        raise SystemExit(1)
