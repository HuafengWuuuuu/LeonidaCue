"""Resolve local inputs beside the checkout, independently of the working directory."""
import json
from pathlib import Path

PROJECT = Path(__file__).resolve().parents[1]
LOCAL = PROJECT.with_name(PROJECT.name + ".local")
BUILD = LOCAL / "build"
DB = LOCAL / "leonida.sqlite"
CONFIG = LOCAL / "paths.json"
_config = json.loads(CONFIG.read_text(encoding="utf-8-sig")) if CONFIG.exists() else {}


def _path(key):
    value = _config.get(key)
    if not value:
        return LOCAL / key
    path = Path(value).expanduser()
    if not path.is_absolute():
        raise ValueError(f"{CONFIG} requires an absolute path for {key}")
    return path


GAME_DIR = _path("game")
GAME_EXE = GAME_DIR / "game_scarlett_master.exe"
APP = _path("app")
GAMESUB = _path("gameSub")
TRANSLATIONS = _path("translations")
