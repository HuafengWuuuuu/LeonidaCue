"""Launcher and catalog integration fixtures."""
from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import tempfile
from pathlib import Path


def write(path: Path, text: str, *, bom: bool = False) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8-sig" if bom else "utf-8")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--build-dir", required=True, type=Path)
    parser.add_argument("--catalog", type=Path)
    args = parser.parse_args()
    catalog = args.catalog or args.build_dir / "LeonidaCatalog.exe"
    pack = args.build_dir / "catalog-test/app/plugins/LeonidaCue/pack.zh-Hans.zip"
    if not pack.is_file():
        raise RuntimeError("Run python scripts/catalog.py first")
    temp = Path(tempfile.mkdtemp(prefix="launcher-test-", dir=args.build_dir))
    bin_dir = temp / "runner/bin"
    plugin = bin_dir / "plugins/LeonidaCue"
    game = temp / "游戏 路径"
    title = game / "game_scarlett_master.exe"
    ini = plugin / "LeonidaCue.ini"
    old = os.environ.get("LARP_GAME_DIR")
    exe = args.build_dir / "test_subtitles.exe"

    def assert_status(expected: int, case: str, title_path: Path | None = None) -> None:
        command = [str(exe), "run", str(title_path), str(bin_dir)] if title_path else [str(exe), "setup", str(bin_dir)]
        result = subprocess.run(command, text=True, capture_output=True)
        output = result.stdout + result.stderr
        if result.returncode != expected or f"setup status {expected} ready 0" not in output:
            raise RuntimeError(f"{case} expected {expected}, got {result.returncode} ({output})")
        print(f"PASS {case}")

    try:
        os.environ.pop("LARP_GAME_DIR", None)
        plugin.mkdir(parents=True)
        game.mkdir(parents=True)
        shutil.copy2(catalog, plugin / "LeonidaCatalog.exe")
        assert_status(3, "missing pack")
        write(plugin / "pack.zh-Hans.zip", "bad")
        assert_status(5, "invalid pack")
        shutil.copy2(pack, plugin / "pack.zh-Hans.zip")
        title.touch()
        (game / "audio.rpf").touch()
        (bin_dir / "larp.exe").touch()
        assert_status(6, "no game configured")
        os.environ["LARP_GAME_DIR"] = str(game)
        assert_status(8, "environment fallback")
        os.environ.pop("LARP_GAME_DIR", None)
        write(temp / "runner/game-dir.txt", f"{game}\nignored\n", bom=True)
        assert_status(8, "LarpCity UTF-8 BOM first line")
        assert_status(6, "explicit missing title overrides stale config", temp / "missing/game_scarlett_master.exe")
        write(temp / "runner/game-dir.txt", "invalid\n")
        assert_status(8, "runner passes Unicode title path", title)
        write(ini, "[LeonidaCue]\nGameDir=..\\relative\n")
        assert_status(7, "relative override rejected even with title", title)
        write(ini, f'[LeonidaCue]\nGameDir = "{game.as_posix()}/"\n', bom=True)
        assert_status(8, "quoted manual game directory")
        write(ini, "[Other]\nGameDir=bad\n[LeonidaCue]\nGameDir=\n")
        (bin_dir / "larp.exe").unlink()
        (bin_dir / "vodka.exe").touch()
        (bin_dir / "vodka-portable.txt").touch()
        write(bin_dir / "launcher-config.json", "{")
        assert_status(6, "malformed launcher JSON")
        write(bin_dir / "launcher-config.json", json.dumps({"paths": {"gameDir": str(game)}}))
        assert_status(8, "VODKA paths.gameDir and blank override")
        if (plugin / "catalog.bin").exists():
            raise RuntimeError("Invalid game produced a catalog")
    finally:
        if old is None:
            os.environ.pop("LARP_GAME_DIR", None)
        else:
            os.environ["LARP_GAME_DIR"] = old
        shutil.rmtree(temp, ignore_errors=True)


if __name__ == "__main__":
    main()
