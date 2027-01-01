"""Offline tests for the release mapping-table and launcher transaction inputs."""
from __future__ import annotations

import argparse
import hashlib
import shutil
import subprocess
import tempfile
from pathlib import Path


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def write(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--build-dir", required=True, type=Path)
    args = parser.parse_args()
    build = args.build_dir.resolve()
    catalog = build / "catalog.bin"
    stamp = build / "catalog.version"
    exe = build / "test_subtitles.exe"
    for path in (catalog, stamp, exe):
        if not path.is_file():
            raise RuntimeError(f"缺少离线测试输入 {path}")
    fields = stamp.read_text(encoding="utf-8").split()
    if len(fields) != 3 or fields[2].lower() != sha256(catalog):
        raise RuntimeError("构建目录中的映射表校验失败")
    staged = build / "app" / "plugins" / "LeonidaCue"
    if staged.parent.parent.exists():
        if (staged / "LeonidaCatalog.exe").exists():
            raise RuntimeError("发布暂存目录仍包含已移除的 LeonidaCatalog.exe")
        for name in ("catalog.bin", "catalog.version", "song-titles.tsv",
                     "fonts/NotoSansSC-Regular.otf", "fonts/NotoSansSC-Bold.otf", "fonts/NotoSansSC-OFL.txt"):
            if not (staged / name).is_file():
                raise RuntimeError(f"发布暂存目录缺少 {name}")
        print("PASS clean staged release contents")

    temp = Path(tempfile.mkdtemp(prefix="launcher-test-", dir=build))
    root = temp / "runner"
    plugin = root / "plugins" / "LeonidaCue"
    title = temp / "game" / "game_scarlett_master.exe"

    def run(expected: int, case: str) -> None:
        result = subprocess.run(
            [str(exe), "setup", str(root)],
            text=True,
            capture_output=True,
        )
        output = result.stdout + result.stderr
        marker = f"setup status {expected} ready {1 if expected == 0 else 0}"
        if result.returncode != expected or marker not in output:
            raise RuntimeError(f"{case} expected {expected}, got {result.returncode} ({output})")
        print(f"PASS {case}")

    try:
        plugin.mkdir(parents=True)
        title.parent.mkdir(parents=True)
        title.touch()

        run(3, "missing mapping table")

        shutil.copy2(catalog, plugin / "catalog.bin")
        run(4, "missing mapping stamp")

        write(plugin / "catalog.version", "1.0.2.1 profile invalidhash\n")
        run(4, "mapping digest mismatch")

        shutil.copy2(stamp, plugin / "catalog.version")
        run(0, "valid prebuilt mapping")

        with (plugin / "catalog.bin").open("ab") as stream:
            stream.write(b"invalid")
        run(4, "changed mapping rejected")

        (plugin / "catalog.bin").write_bytes(b"LC080v1\0" + bytes(8))
        write(plugin / "catalog.version", "1.0.2.1-test pack " + sha256(plugin / "catalog.bin"))
        run(10, "invalid catalog structure rejected after digest check")
    finally:
        shutil.rmtree(temp, ignore_errors=True)


if __name__ == "__main__":
    main()
