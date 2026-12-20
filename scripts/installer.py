"""Build the Windows installer executable."""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

from common import PROJECT_ROOT, find_csc, require_file, run_checked


def build_installer(output: Path, app: Path | None = None) -> None:
    root = PROJECT_ROOT
    output = output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    bridge = (app / "plugins/LeonidaAudioBridge.asi"
              if app else output / "LeonidaAudioBridge.asi")
    files = [root / "third_party/minhook/LICENSE.txt",
             root / "runtime/diagnostic.luau", bridge,
             root / "runtime/LeonidaCue.ini", root / "LICENSE",
             root / "THIRD_PARTY_NOTICES.md"]
    # The font binaries are fetched from their official upstream releases at
    # install time. Keep only the license texts in the installer resources.
    for family in ("LXGWWenKaiGBLite", "ChillRoundGothic"):
        files.append(root / "third_party/fonts" / (family + "-OFL.txt"))
    # Release installers carry the already-built, version-bound mapping. The
    # installer never reads the game directory or rebuilds this data.
    files.extend([root / "build/catalog.bin", root / "build/catalog.version"])
    files = [require_file(path) for path in files]
    resources: list[str] = []
    for index, path in enumerate(files):
        path = path.resolve()
        if "," in str(path):
            raise RuntimeError(f"csc resource paths cannot contain commas: {path}")
        resources.append(f"/resource:{path},file{index}")
    source = sorted((root / "installer").glob("*.cs"))
    run_checked([
        find_csc(), "/nologo", "/platform:x64", "/optimize+", "/codepage:65001",
        "/target:exe", "/main:Setup", "/r:System.IO.Compression.dll",
        "/r:System.Web.Extensions.dll", "/r:System.Windows.Forms.dll",
        "/r:System.Drawing.dll", f"/out:{output / 'LeonidaInstaller.exe'}",
        *resources, *sorted((root / "src/catalog").glob("*.cs")), *source,
    ])


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--app", type=Path)
    args = parser.parse_args()
    try:
        build_installer(args.output, args.app)
    except (RuntimeError, OSError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        raise SystemExit(1)
