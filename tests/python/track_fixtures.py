"""Optional archive inputs used only for offline comparisons."""
import os
import unittest

import lc_paths as lc


def require_track_tables():
    missing = [name for name in ("music", "radio")
               if not (lc.GAMESUB / name / "tracks.sqlite").is_file()]
    if missing:
        message = "Missing offline tracks.sqlite for " + ", ".join(missing)
        if os.environ.get("LEONIDA_ALLOW_MISSING_TRACKS") == "1":
            raise unittest.SkipTest(message)
        raise FileNotFoundError(message + ". Set gameSub in paths.json or use --allow-missing-tracks.")
