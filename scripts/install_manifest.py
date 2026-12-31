"""Read the file list shared by the installer and manual release tooling."""
from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path

from common import PROJECT_ROOT


MANIFEST = PROJECT_ROOT / "installer/files.txt"


@dataclass(frozen=True)
class Entry:
    kind: str
    destination: str
    source: str = ""

    def input_path(self, output: Path) -> Path:
        if self.source.startswith("build/"):
            return output / self.source.removeprefix("build/")
        return PROJECT_ROOT / self.source


def _read() -> tuple[Entry, ...]:
    items = []
    destinations = set()
    for line in MANIFEST.read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        entry = Entry(*line.split("\t"))
        kind = entry.kind
        if (kind not in {"payload", "config", "manual", "legacy", "user"}
                or bool(entry.source) != (kind in {"payload", "config", "manual"})):
            raise ValueError(f"Invalid installation manifest entry: {line}")
        for name in (entry.destination, entry.source):
            if name and (any(part in {"", ".", ".."} for part in name.split("/"))
                         or ":" in name or "\\" in name):
                raise ValueError(f"Invalid installation manifest path: {name}")
        destination = entry.destination.casefold()
        if destination in destinations:
            raise ValueError(f"Duplicate installation destination: {entry.destination}")
        destinations.add(destination)
        items.append(entry)
    return tuple(items)


ENTRIES = _read()
PAYLOAD = tuple(entry for entry in ENTRIES if entry.kind in {"payload", "config"})
MANUAL = tuple(entry for entry in ENTRIES if entry.source)
