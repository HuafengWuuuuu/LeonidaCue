"""Offline integration tests for the DLL-first installer."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import tempfile
from pathlib import Path


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--runner", required=True, type=Path)
    parser.add_argument("--build-dir", required=True, type=Path)
    parser.add_argument("--game", type=Path)
    parser.add_argument("--pack", type=Path)
    args = parser.parse_args()
    exe = args.build_dir / "LeonidaInstaller.exe"
    root = Path(tempfile.mkdtemp(prefix="installer-test-", dir=args.build_dir))
    target = root / "VISE fixture"

    def invoke(expected: int, action: str, target_path: Path = target, *, key: str | None = None) -> str:
        environment = dict(os.environ)
        environment["LEONIDA_CUE_OFFLINE"] = "1"
        result = subprocess.run(
            [str(exe), "--target", str(target_path), action, *(["--hotkey", key] if key is not None else [])],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=environment,
        )
        output = result.stdout.decode("utf-8", errors="replace")
        if result.returncode != expected:
            raise RuntimeError(f"{action} exit {result.returncode} expected {expected}\n{output}")
        return output

    def check(condition: bool, label: str, output: str) -> None:
        if not condition:
            raise RuntimeError(f"FAIL installer {label}\n{output}")
        print(f"PASS installer {label}")

    try:
        for relative in (
            "vise_core.dll", "plugins/vise-luau.asi",
            "profiles/1.0.2.1.json", "profiles/natives.1.0.2.1.json",
        ):
            destination = target / relative
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(args.runner / relative, destination)
        # Reuse the fixture's already validated private fonts so this test is
        # deterministic and never depends on network availability.
        source_fonts = args.runner / "plugins/LeonidaCue/fonts"
        if source_fonts.is_dir():
            target_fonts = target / "plugins/LeonidaCue/fonts"
            target_fonts.mkdir(parents=True, exist_ok=True)
            for source in source_fonts.glob("*.ttf"):
                shutil.copy2(source, target_fonts / source.name)

        output = invoke(0, "--verify")
        check("VISE" in output and "0.7.1" in output and "Catalog will be installed" in output,
              "DLL-first discovery without game directory", output)

        output = invoke(0, "--install")
        mod = target / "plugins/LeonidaCue"
        catalog = mod / "catalog.bin"
        stamp = mod / "catalog.version"
        titles = mod / "song-titles.tsv"
        asi = target / "plugins/LeonidaAudioBridge.asi"
        script = target / "scripts/diagnostic.luau"
        check(catalog.is_file() and stamp.is_file() and titles.is_file() and
              asi.is_file() and script.is_file(),
              "install embeds catalog and song titles", output)
        check(digest(titles) == digest(args.build_dir / "song-titles.tsv"),
              "installer and staged song titles are identical", output)
        check(stamp.read_text(encoding="utf-8").split()[-1] == digest(catalog),
              "catalog checksum is recorded", output)

        legacy = mod / "LeonidaCatalog.exe"
        legacy.write_bytes(b"legacy helper")
        output = invoke(0, "--install")
        check(not legacy.exists(), "install removes legacy catalog helper", output)

        old_pack = mod / "pack.zh-Hans.zip"
        old_pack.write_bytes(b"legacy subtitle pack")
        output = invoke(0, "--install")
        check(not old_pack.exists(), "install removes legacy subtitle pack", output)

        settings = mod / "LeonidaCue.ini"
        check("PanelHotkey=Equals" in settings.read_text(encoding="utf-8-sig"),
              "fresh install uses equals", output)
        settings.write_text("[LeonidaCue]\nTestMode=1\nUserKey=保留\n", encoding="utf-8")
        before = digest(settings)
        output = invoke(0, "--install")
        check(digest(settings) == before and catalog.is_file(),
              "repeat install preserves settings and catalog", output)
        output = invoke(0, "--verify")
        check("PanelHotkey=Equals" in output, "legacy INI defaults to equals", output)
        for bad in ("Ctrl", "Alt+F4", "Ctrl+Ctrl+M", "Esc", "F25", "Ctrl+"):
            output = invoke(1, "--install", key=bad)
            check(digest(settings) == before, "invalid chord rejected without writing", output)
        output = invoke(0, "--install", key="ctrl+f11")
        updated = settings.read_bytes()
        check(b"PanelHotkey=Ctrl+F11" in updated and
              updated.replace(b"PanelHotkey=Ctrl+F11\r\n", b"") ==
              "[LeonidaCue]\r\nTestMode=1\r\nUserKey=保留\r\n".encode(),
              "hotkey update preserves existing values and encoding", output)
        output = invoke(0, "--install")
        check(updated == settings.read_bytes(), "repair retains custom chord", output)
        output = invoke(0, "--rollback")
        check(before == digest(settings), "restore exact pre-hotkey INI", output)
        for encoding in ("utf-8-sig", "utf-16"):
            original = "[Other]\nPanelHotkey=F8\n[LeonidaCue]\n; 注释\nPanelHotkey=F11\nTestMode=1"
            settings.write_bytes(original.encode(encoding))
            output = invoke(0, "--install", key="alt+m")
            check(settings.read_bytes() == original.replace("=F11", "=Alt+M").encode(encoding),
                  "edit correct section and preserve BOM and line endings", output)
            output = invoke(0, "--verify")
            check("PanelHotkey=Alt+M" in output, "installer reads saved shortcut", output)

        native = target / "profiles/natives.1.0.2.1.json"
        original_native = native.read_bytes()
        native.write_text(json.dumps({"build": "wrong", "natives": []}), encoding="utf-8")
        broken = digest(native)
        output = invoke(0, "--install")
        check("natives.1.0.2.1.json" in output and digest(native) == broken,
              "incompatible native profile warns without overwriting VISE", output)
        native.write_text("{", encoding="utf-8")
        output = invoke(0, "--verify")
        check("natives.1.0.2.1.json" in output, "malformed profile warning", output)
        native.write_bytes(original_native)

        minimal = root / "core only"
        minimal.mkdir()
        core = minimal / "vise_core.dll"
        shutil.copy2(args.runner / "vise_core.dll", core)
        output = invoke(0, "--install", core)
        check("0.7.1" in output and "vise-luau.asi" in output and "profiles/" in output
              and (minimal / "plugins/LeonidaAudioBridge.asi").is_file()
              and digest(core) == digest(args.runner / "vise_core.dll"),
              "core only allows install and warns about runtime dependencies", output)
        output = invoke(0, "--rollback", minimal)
        check(not (minimal / "plugins/LeonidaAudioBridge.asi").exists(),
              "core only rollback", output)
        output = invoke(0, "--list", root)
        check(str(minimal) in output and str(target) in output, "show both core locations", output)

        output = invoke(0, "--uninstall")
        check(not asi.exists() and not script.exists() and not catalog.exists() and settings.exists(),
              "uninstall keeps user settings", output)
        output = invoke(0, "--rollback")
        check(asi.exists() and script.exists() and catalog.exists(),
              "rollback restores installed files", output)

        invalid = root / "invalid"
        invalid.mkdir()
        (invalid / "vise_core.dll").write_bytes(b"not a PE module")
        output = invoke(1, "--verify", invalid)
        check("VISE" in output or "未找到" in output,
              "invalid VISE core rejected", output)
    finally:
        shutil.rmtree(root, ignore_errors=True)


if __name__ == "__main__":
    main()
