"""Developer entry point for the compiled installer."""
from __future__ import annotations

import argparse
import subprocess
import sys

from common import BUILD_DIR, load_config


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--target")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--verify-only", dest="action", action="store_const", const="--verify")
    modes.add_argument("--list", dest="action", action="store_const", const="--list")
    modes.add_argument("--rollback", dest="action", action="store_const", const="--rollback")
    modes.add_argument("--uninstall", dest="action", action="store_const", const="--uninstall")
    parser.set_defaults(action="--install")
    parser.add_argument("--pack")
    args = parser.parse_args()
    target = args.target
    if not target and args.action != "--list":
        target = load_config().get("app")
    command = [str(BUILD_DIR / "LeonidaInstaller.exe"), args.action]
    if target:
        command += ["--target", target]
    if args.pack:
        command += ["--pack", args.pack]
    result = subprocess.run(command)
    if result.returncode:
        raise RuntimeError("Installer operation failed")


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        raise SystemExit(1)
