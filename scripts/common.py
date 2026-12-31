"""Shared paths and process helpers for the repository scripts."""
from __future__ import annotations

import hashlib
import json
import os
import shutil
import struct
import subprocess
from pathlib import Path
from typing import Sequence


PROJECT_ROOT = Path(__file__).resolve().parent.parent
LOCAL_ROOT = PROJECT_ROOT.with_name(PROJECT_ROOT.name + ".local")
# Standalone exports use their own build/ for prebuilt inputs and outputs.
BUILD_DIR = (PROJECT_ROOT if (PROJECT_ROOT / "build.py").is_file() else LOCAL_ROOT) / "build"
CONFIG_FILE = LOCAL_ROOT / "paths.json"


def load_config() -> dict:
    if not CONFIG_FILE.is_file():
        return {}
    return json.loads(CONFIG_FILE.read_text(encoding="utf-8-sig"))


def configured_path(config: dict, key: str) -> Path | None:
    value = config.get(key)
    if not value:
        return None
    path = Path(value).expanduser()
    if not path.is_absolute():
        raise RuntimeError(f"{CONFIG_FILE} requires an absolute path for {key}")
    return path


def require_file(path: Path, message: str | None = None) -> Path:
    if not path.is_file():
        raise RuntimeError(message or f"Missing file: {path}")
    return path


def run_checked(args: Sequence[os.PathLike | str], *, cwd: Path = PROJECT_ROOT) -> None:
    command = [os.fspath(arg) for arg in args]
    print("+", subprocess.list2cmdline(command), flush=True)
    result = subprocess.run(command, cwd=cwd)
    if result.returncode:
        raise RuntimeError(f"Command failed with exit code {result.returncode}")


def find_executable(name: str) -> str:
    path = shutil.which(name)
    if not path:
        raise RuntimeError(f"Required executable was not found on PATH: {name}")
    return path


def find_csc() -> str:
    windir = Path(os.environ.get("WINDIR", r"C:\Windows"))
    candidates = [
        windir / "Microsoft.NET/Framework64/v4.0.30319/csc.exe",
        windir / "Microsoft.NET/Framework/v4.0.30319/csc.exe",
    ]
    for candidate in candidates:
        if candidate.is_file():
            return str(candidate)
    return find_executable("csc.exe")


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for block in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest().upper()


def verify_release_catalog(directory: Path) -> None:
    """Reject stale Chinese-only inputs even if their old checksum is valid."""
    path = directory / "catalog.bin"
    fields = (directory / "catalog.version").read_text(encoding="utf-8").split()
    if len(fields) != 3 or fields[2].upper() != sha256(path):
        raise RuntimeError("catalog.bin does not match catalog.version")
    with path.open("rb") as stream:
        length = path.stat().st_size
        if length < 32:
            raise RuntimeError("Truncated catalog")
        magic, entries, count = struct.unpack("<8sII", stream.read(16))
        stream.seek(-16, os.SEEK_END)
        size, rows, tag = struct.unpack("<II8s", stream.read(16))
        if (magic != b"LC080v1\0" or tag != b"LCORG02\0" or not entries or not count
                or count != rows or not size or 36 + 80 * entries + 20 * rows + size >= length):
            raise RuntimeError("Expected a bilingual release catalog")


def copy_atomic(source: Path | bytes, destination: Path) -> None:
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary = destination.with_name(destination.name + ".tmp-" + os.urandom(8).hex())
    try:
        if isinstance(source, bytes):
            temporary.write_bytes(source)
        else:
            shutil.copy2(source, temporary)
        os.replace(temporary, destination)
    finally:
        temporary.unlink(missing_ok=True)
