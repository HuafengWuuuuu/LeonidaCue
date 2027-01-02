"""Export a source-only tree without the private local checkout."""
from __future__ import annotations

import argparse
import re
import shutil
import sys
import uuid
from collections import deque

from common import BUILD_DIR, LOCAL_ROOT, PROJECT_ROOT


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--version", default="0.8.84")
    parser.add_argument("--staging", action="store_true")
    args = parser.parse_args()
    if not re.fullmatch(r"\d+\.\d+\.\d+", args.version):
        raise RuntimeError("Invalid version")
    output = (BUILD_DIR / f"source-{uuid.uuid4().hex}" if args.staging
              else LOCAL_ROOT / "release" / f"LeonidaCue-{args.version}")
    if output.exists():
        raise RuntimeError(f"Already exists: {output}")
    for directory in (output / "src/catalog", output / "runtime", output / "third_party", output / "scripts", output / "installer", output / "docs"):
        directory.mkdir(parents=True, exist_ok=True)
    for name in ("README.md", "LICENSE", "THIRD_PARTY_NOTICES.md", ".gitignore",
                 "CONTRIBUTING.md", "CODE_OF_CONDUCT.md", "SECURITY.md", "docs/BUILD.md", "docs/manual-install.txt",
                 "README.en.md", "THIRD_PARTY_NOTICES.en.md", "CONTRIBUTING.en.md", "CODE_OF_CONDUCT.en.md",
                 "SECURITY.en.md", "docs/BUILD.en.md", "docs/manual-install.en.txt", "requirements-dev.txt",
                 "docs/DEPENDENCIES.md", "docs/DEPENDENCIES.en.md",
                 "docs/screenshots/layout-editor-latest.webp", "docs/screenshots/settings-panel-latest.webp",
                 "docs/screenshots/radio-lyrics-latest.webp",
                 "docs/screenshots/dialogue-and-lyrics.webp", "docs/screenshots/radio-and-lyrics.webp",
                 "docs/screenshots/native-notifications.webp",
                 "third_party/VISE-LICENSE.txt", "third_party/Luau-LICENSE.txt"):
        (output / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(PROJECT_ROOT / name, output / name)
    for name in ("build.py", "common.py", "helper.py", "installer.py", "install_manifest.py",
                 "catalog.py", "song_titles.py", "package_manual.py"):
        shutil.copy2(PROJECT_ROOT / "scripts" / name, output / "scripts" / name)
    shutil.copy2(PROJECT_ROOT / "scripts/release_build.py", output / "build.py")
    for source in (PROJECT_ROOT / "installer").glob("*.cs"):
        shutil.copy2(source, output / "installer" / source.name)
    shutil.copy2(PROJECT_ROOT / "installer/files.txt", output / "installer/files.txt")
    for source in (PROJECT_ROOT / "runtime/LeonidaCue.ini", PROJECT_ROOT / "runtime/diagnostic.luau"):
        shutil.copy2(source, output / "runtime" / source.name)
    shutil.copytree(PROJECT_ROOT / "third_party/minhook", output / "third_party/minhook")
    shutil.copytree(PROJECT_ROOT / "third_party/fonts", output / "third_party/fonts", ignore=shutil.ignore_patterns("*.ttf", "*.ttc"))
    for source in (PROJECT_ROOT / "src/catalog").glob("*.cs"):
        shutil.copy2(source, output / "src/catalog" / source.name)
    queue = deque(["bridge.cpp"])
    while queue:
        name = queue.popleft()
        if not re.fullmatch(r"[a-z0-9_]+\.(?:hpp|cpp)", name):
            raise RuntimeError(f"Unexpected file {name}")
        destination = output / "src" / name
        if destination.exists():
            continue
        source = PROJECT_ROOT / "src" / name
        shutil.copy2(source, destination)
        for line in destination.read_text(encoding="utf-8").splitlines():
            match = re.match(r"\s*#include\s+\"([^\"]+\.hpp)\"", line)
            if match:
                queue.append(match.group(1))
    print(output)


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        raise SystemExit(1)
