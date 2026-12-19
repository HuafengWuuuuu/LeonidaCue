"""Reject private game data from the tracked repository."""
from __future__ import annotations

import re
import subprocess
import sys


FORBIDDEN = re.compile(
    r"(^|/)(paths\.json|pack\.zh-.*\.zip|.*\.(rpf|lcad|wav|pcm|dmp|sqlite|db))$"
    r"|(^|/)(logs|recordings|leonida-diagnostics)/", re.IGNORECASE
)


def main() -> None:
    result = subprocess.run(["git", "ls-files", "-z"], check=True, capture_output=True)
    bad = [line for line in result.stdout.decode("utf-8", errors="replace").split("\0") if FORBIDDEN.search(line)]
    if bad:
        for path in bad:
            print(f"Forbidden repository file: {path}", file=sys.stderr)
        raise SystemExit(1)
    print("repository content check passed")


if __name__ == "__main__":
    main()
