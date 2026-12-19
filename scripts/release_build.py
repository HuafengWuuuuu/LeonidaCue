"""Build a standalone Windows package from the source export or checkout."""
import subprocess
import sys
from pathlib import Path


if __name__ == "__main__":
    here = Path(__file__).resolve().parent
    scripts = here / "scripts" if (here / "scripts/build.py").is_file() else here
    raise SystemExit(subprocess.call([sys.executable, scripts / "build.py", "--release", *sys.argv[1:]]))
