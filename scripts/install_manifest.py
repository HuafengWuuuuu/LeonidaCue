"""Read the file list shared by the installer and manual release tooling."""
from __future__ import annotations

from dataclasses import dataclass
import json
from pathlib import Path
import re

from common import PROJECT_ROOT, sha256


MANIFEST = PROJECT_ROOT / "installer/files.txt"
PACKAGE_ROOT = "packages/leonidacue"
PACKAGE_MANIFEST = f"{PACKAGE_ROOT}/vise.mod.json"
CATALOG_ASSET = "LeonidaCue-catalog-zh-Hans.zip"
CATALOG_MANIFEST = "catalog-manifest.json"
CATALOG_FILES = {"catalog": "catalog.bin", "versionFile": "catalog.version"}
CATALOG_SOURCES = {f"build/{name}" for name in CATALOG_FILES.values()}


def file_metadata(path: Path) -> dict:
    return {"size": path.stat().st_size, "sha256": sha256(path).lower()}


def catalog_manifest(directory: Path) -> dict:
    files = {key: file_metadata(directory / name) for key, name in CATALOG_FILES.items()}
    fields = (directory / "catalog.version").read_text(encoding="utf-8").split()
    if len(fields) != 3 or fields[2].lower() != files["catalog"]["sha256"]:
        raise RuntimeError("catalog.bin does not match catalog.version")
    if not re.fullmatch(r"[a-fA-F0-9]{64}", fields[1]):
        raise RuntimeError("catalog.version has an invalid pack hash")
    return {
        "schema": "leonida.catalog.v1",
        "language": "zh-Hans",
        "assetName": CATALOG_ASSET,
        "profile": fields[0],
        "packHash": fields[1].lower(),
        **files,
    }


def catalog_manifest_bytes(manifest: dict) -> bytes:
    return (json.dumps(manifest, indent=2) + "\n").encode("utf-8")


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
    destinations = {}
    for line in MANIFEST.read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        entry = Entry(*line.split("\t"))
        kind = entry.kind
        with_source = {"payload", "config", "manual", "package", "package-payload"}
        if (kind not in with_source | {"legacy", "user", "residue"}
                or bool(entry.source) != (kind in with_source)
                or entry.destination.startswith(PACKAGE_ROOT + "/") != kind.startswith("package")):
            raise ValueError(f"Invalid installation manifest entry: {line}")
        for name in (entry.destination, entry.source):
            if name and (any(part in {"", ".", ".."} for part in name.split("/"))
                         or ":" in name or "\\" in name):
                raise ValueError(f"Invalid installation manifest path: {name}")
        destination = entry.destination.casefold()
        # The old manual ZIP includes an English notice that the flat installer
        # never wrote. Track it for migration without changing any prior index.
        if destination in destinations and {kind, destinations[destination]} != {"manual", "residue"}:
            raise ValueError(f"Duplicate installation destination: {entry.destination}")
        destinations[destination] = kind
        items.append(entry)
    return tuple(items)


ENTRIES = _read()
PAYLOAD = tuple(entry for entry in ENTRIES if entry.kind in {"payload", "config", "package-payload"})
MANUAL = tuple(entry for entry in ENTRIES if entry.kind in {"payload", "config", "manual"})
_flat_entries = {entry.destination: entry for entry in ENTRIES if not entry.kind.startswith("package")}
PACKAGE_FILES = tuple(
    (entry, _flat_entries[entry.source] if entry.kind == "package" else entry)
    for entry in ENTRIES if entry.kind.startswith("package")
)


def package_manifest() -> bytes:
    header = (PROJECT_ROOT / "src/runtime_status_payload.hpp").read_text(encoding="utf-8")
    version, = re.findall(r'\bbridgeVersion\s*=\s*"(\d+\.\d+\.\d+)"', header)
    document = {
        "schema": "vise.mod.v1",
        "id": PACKAGE_ROOT.rsplit("/", 1)[-1],
        "name": "Leonida Cue",
        "version": version,
        "entry": "scripts/diagnostic.luau",
        "plugins": ["plugins/LeonidaAudioBridge.asi"],
    }
    return (json.dumps(document, indent=2) + "\n").encode("utf-8")
