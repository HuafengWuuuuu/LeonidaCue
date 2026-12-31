"""Build a standalone Windows package from the source export or checkout."""
import subprocess
import sys
from pathlib import Path


if __name__ == "__main__":
    here = Path(__file__).resolve().parent
    build = here / "scripts/build.py"
    if not build.is_file():
        build = here / "build.py"
    raise SystemExit(subprocess.call([sys.executable, build, "--release", *sys.argv[1:]]))
