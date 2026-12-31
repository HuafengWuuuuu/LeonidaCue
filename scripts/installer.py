"""Build the Windows installer executable."""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

from common import PROJECT_ROOT, find_csc, require_file, run_checked
from install_manifest import MANIFEST, PAYLOAD


def build_installer(output: Path, app: Path | None = None) -> None:
    root = PROJECT_ROOT
    output = output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    resources = [f"/resource:{MANIFEST},install-manifest"]
    for index, entry in enumerate(PAYLOAD):
        path = (app / entry.destination if app and entry.source == "build/LeonidaAudioBridge.asi"
                else entry.input_path(output))
        require_file(path)
        path = path.resolve()
        if "," in str(path):
            raise RuntimeError(f"csc resource paths cannot contain commas: {path}")
        resources.append(f"/resource:{path},file{index}")
    source = sorted((root / "installer").glob("*.cs"))
    source.append(root / "src/catalog/TextFile.cs")
    run_checked([
        find_csc(), "/nologo", "/platform:x64", "/optimize+", "/codepage:65001",
        "/target:exe", "/main:Setup", "/r:System.IO.Compression.dll",
        "/r:System.Web.Extensions.dll", "/r:System.Windows.Forms.dll",
        "/r:System.Drawing.dll", f"/out:{output / 'LeonidaInstaller.exe'}",
        *resources, *source,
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
