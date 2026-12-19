"""Run the repository's offline and native tests."""
from __future__ import annotations

import argparse
import os
import subprocess
import sys

from common import BUILD_DIR, LOCAL_ROOT, PROJECT_ROOT, configured_path, load_config, sha256
from catalog import resolve_game


def run(command: list[str], *, env: dict | None = None) -> None:
    print("+", subprocess.list2cmdline(command), flush=True)
    result = subprocess.run(command, env=env, cwd=LOCAL_ROOT)
    if result.returncode:
        raise RuntimeError(f"Test failed with exit code {result.returncode}")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--replay", action="store_true")
    parser.add_argument("--installer", action="store_true")
    parser.add_argument("--allow-missing-tracks", action="store_true",
                        help="Skip archive comparisons only when the track databases are absent")
    args = parser.parse_args()
    index = BUILD_DIR / "catalog.bin"
    stamp = BUILD_DIR / "catalog.version"
    fields = stamp.read_text(encoding="utf-8").split() if stamp.is_file() else []
    if not index.is_file() or len(fields) != 3 or fields[2].upper() != sha256(index):
        raise RuntimeError("Missing or invalid test index. Run python scripts/catalog.py first.")
    env = os.environ.copy()
    env["LEONIDA_ALLOW_MISSING_TRACKS"] = "1" if args.allow_missing_tracks else "0"
    env["PYTHONPATH"] = os.pathsep.join([str(PROJECT_ROOT / "tools"), str(PROJECT_ROOT / "tests/python"),
                                         str(BUILD_DIR / "emulator"), str(BUILD_DIR / "ui-test"), env.get("PYTHONPATH", "")])
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    run([sys.executable, "-m", "unittest", "discover", "-s", str(PROJECT_ROOT / "tests/python")], env=env)
    for unit in ("test_level", "test_spatial", "test_mix", "test_priority", "test_subtitles", "test_voice", "test_layout"):
        run([str(BUILD_DIR / f"{unit}.exe")])
    run([str(BUILD_DIR / "test_runner.exe"), str(BUILD_DIR / "LeonidaAudioBridge.asi")])
    run([sys.executable, str(PROJECT_ROOT / "tests/launcher.py"), "--build-dir", str(BUILD_DIR)])
    if args.installer:
        config = load_config()
        runner = configured_path(config, "app")
        if not runner:
            raise RuntimeError("Set app in paths.json to test the installer")
        pack = configured_path(config, "pack") or BUILD_DIR / "catalog-test/app/plugins/LeonidaCue/pack.zh-Hans.zip"
        run([sys.executable, str(PROJECT_ROOT / "tests/installer.py"), "--runner", str(runner),
             "--game", str(resolve_game(config)), "--pack", str(pack), "--build-dir", str(BUILD_DIR)])
    if args.replay:
        replay = BUILD_DIR / "replay.txt"
        if not replay.is_file():
            raise RuntimeError("Missing replay.txt")
        run([str(BUILD_DIR / "test_subtitles.exe"), "replay"])
    run([sys.executable, str(PROJECT_ROOT / "tools/panel.py")], env=env)
    run([sys.executable, str(PROJECT_ROOT / "tests/python/test_capture.py")], env=env)


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError, KeyError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        raise SystemExit(1)
