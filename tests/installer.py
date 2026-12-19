"""Installer integration fixtures."""
from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import subprocess
import tempfile
from pathlib import Path


def write(path: Path, text: str, *, bom: bool = False) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8-sig" if bom else "utf-8")


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--runner", required=True, type=Path)
    parser.add_argument("--game", required=True, type=Path)
    parser.add_argument("--pack", required=True, type=Path)
    parser.add_argument("--build-dir", required=True, type=Path)
    args = parser.parse_args()
    exe = args.build_dir / "LeonidaInstaller.exe"
    root = Path(tempfile.mkdtemp(prefix="installer-test-", dir=args.build_dir))
    install_root = root / "旧 安装"
    bin_dir = install_root / "bin"
    mod = bin_dir / "plugins/LeonidaCue"
    asi = bin_dir / "plugins/LeonidaAudioBridge.asi"

    def invoke(expected: int, action: str, zip_path: Path | None = None, *, target: Path = install_root) -> str:
        command = [str(exe), "--target", str(target), action]
        if zip_path:
            command += ["--pack", str(zip_path)]
        result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        try:
            output = result.stdout.decode("utf-8")
        except UnicodeDecodeError:
            output = result.stdout.decode("mbcs", errors="replace")
        if result.returncode != expected:
            raise RuntimeError(f"{action} exit {result.returncode} expected {expected} {output}")
        return output

    def assert_fixture(condition: bool, label: str, output: str) -> None:
        if not condition:
            raise RuntimeError(f"Failed {label} {output}")
        print(f"PASS installer {label}")

    try:
        for path in (mod, bin_dir / "profiles", bin_dir / "scripts"):
            path.mkdir(parents=True, exist_ok=True)
        for file in ("vise_core.dll", "profiles/1.0.2.1.json", "profiles/natives.1.0.2.1.json"):
            shutil.copy2(args.runner / file, bin_dir / file)
        write(install_root / "game-dir.txt", f"{args.game}\nignored\n", bom=True)
        write(bin_dir / "larp.exe", "fixture")
        output = invoke(1, "--install")
        assert_fixture("VISE" in output and not (bin_dir / ".leonida-install").exists(), "missing VISE, no writes", output)
        shutil.copy2(args.runner / "plugins/vise-luau.asi", bin_dir / "plugins/vise-luau.asi")
        wrapper = root / "整合启动器" / "Start Here.exe"
        write(wrapper, "not executable")
        nested = wrapper.parent / "runtime" / "custom" / "host"
        nested.parent.mkdir(parents=True)
        shutil.copytree(bin_dir, nested)
        (nested / "larp.exe").rename(nested / "Renamed.exe")
        write(wrapper.parent / "launcher-config.json", json.dumps({"paths": {"gameDir": str(args.game)}}))
        output = invoke(0, "--verify", target=wrapper)
        assert_fixture("VISE" in output and "OK --verify" in output and not (nested / ".leonida-install").exists(),
                       "renamed nested runtime and outer launcher config", output)
        write(nested / "game-dir.txt", str(args.game))
        output = invoke(0, "--verify", target=nested / "Renamed.exe")
        assert_fixture("OK --verify" in output, "renamed EXE and local game path", output)
        shutil.copytree(nested, wrapper.parent / ".leonida-install" / "backup")
        write(wrapper.parent / "runtime" / "partial" / "vise_core.dll", "incomplete")
        output = invoke(0, "--verify", target=wrapper)
        assert_fixture("OK --verify" in output, "skip backups and incomplete copies", output)
        second = wrapper.parent / "other"
        shutil.copytree(nested, second)
        output = invoke(1, "--install", target=wrapper)
        assert_fixture(not any((d / ".leonida-install").exists() for d in (nested, second)),
                       "multiple valid VISE targets require selection", output)
        output = invoke(0, "--verify", target=second / "vise_core.dll")
        assert_fixture("OK --verify" in output, "explicit VISE target", output)
        write(second / "profiles/natives.1.0.2.1.json", '{"build":"wrong"}')
        output = invoke(1, "--verify", target=second)
        assert_fixture("VISE" in output, "incompatible native profile rejected", output)
        shutil.copy2(nested / "profiles/natives.1.0.2.1.json", second / "profiles/natives.1.0.2.1.json")
        write(second / "vise_core.dll", "wrong module")
        output = invoke(1, "--install", target=second / "Renamed.exe")
        assert_fixture("VISE" in output and not (second / ".leonida-install").exists(),
                       "invalid core rejected before writing", output)
        output = invoke(0, "--verify", target=wrapper)
        assert_fixture("OK --verify" in output, "ignore invalid modules in other folders", output)
        outer = install_root / "Launcher.exe"
        write(outer, "not executable")
        (bin_dir / "larp.exe").rename(bin_dir / "CustomHost.exe")
        output = invoke(0, "--verify", target=bin_dir / "CustomHost.exe")
        assert_fixture("OK --verify" in output, "renamed bin host and parent game-dir.txt", output)
        (bin_dir / "CustomHost.exe").rename(bin_dir / "larp.exe")
        write(mod / "LeonidaCue.ini", "[LeonidaCue]\nTestMode=1\nUserKey=保留\n", bom=True)
        write(mod / "Display.ini", "[Display]\nNPC=Custom\nNPCX=34\n")
        write(mod / "catalog.bin", "fixture-cache")
        write(mod / "LeonidaCatalog.exe", "old")
        write(bin_dir / "scripts/other.luau", "other")
        write(asi, "old")
        protected = [mod / "LeonidaCue.ini", mod / "Display.ini", bin_dir / "scripts/other.luau"]
        hashes = [digest(path) for path in protected]
        output = invoke(1, "--install", asi)
        assert_fixture(not (bin_dir / ".leonida-install").exists(), "bad explicit ZIP rejected", output)
        write(mod / "pack.zh-Hans.zip", "outdated")
        output = invoke(0, "--verify", args.pack)
        assert_fixture("Update plugins/LeonidaCue/pack.zh-Hans.zip" in output
                       and (mod / "pack.zh-Hans.zip").read_bytes() == b"outdated",
                       "explicit pack verification leaves old file intact", output)
        shutil.copy2(args.pack, mod / "pack.zh-Hans.zip")
        output = invoke(0, "--verify")
        assert_fixture("LARP" in output and not (bin_dir / ".leonida-install").exists(), "LARP root, first line, dry run", output)
        # Holding the ASI open on Windows prevents replacing the last staged file.
        with asi.open("rb"):
            output = invoke(1, "--install")
        assert_fixture("已自动恢复" in output and (mod / "LeonidaCatalog.exe").read_bytes() == b"old"
                       and not (bin_dir / "scripts/diagnostic.luau").exists(),
                       "mid-commit lock and automatic recovery", output)
        output = invoke(0, "--install")
        cache, stamp = mod / "catalog.bin", mod / "catalog.version"
        assert_fixture(stamp.exists() and stamp.read_text().split()[-1] == digest(cache)
                       and cache.stat().st_size > 100000000, "catalog ready before first game launch", output)
        created = cache.stat().st_mtime_ns
        check = subprocess.run([str(mod / "LeonidaCatalog.exe"), str(args.game / "game_scarlett_master.exe")],
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
        assert_fixture(check.returncode == 0 and created == cache.stat().st_mtime_ns and
                       b"Local catalog ready" not in check.stdout, "startup reuses installer catalog", str(check.stdout))
        assert_fixture((mod / "LICENSE.txt").exists() and (mod / "THIRD_PARTY_NOTICES.md").exists(), "license notices installed", output)
        output = invoke(0, "--verify")
        assert_fixture("Update " not in output and "Same plugins/LeonidaCue/LICENSE.txt" in output,
                       "installed resources match", output)
        latest = bin_dir / ".leonida-install/latest"
        point = latest.read_text(encoding="utf-8").strip()
        output = invoke(0, "--install")
        assert_fixture(latest.read_text(encoding="utf-8").strip() == point and [digest(path) for path in protected] == hashes
                       and cache.stat().st_mtime_ns == created,
                       "upgrade and repeated install preserve old settings and cache", output)
        write(mod / "personal.txt", "keep")
        script = bin_dir / "scripts/diagnostic.luau"
        own_script = script.read_bytes()
        write(script, "other plugin")
        output = invoke(1, "--uninstall")
        assert_fixture(asi.exists() and script.read_text() == "other plugin", "foreign script protected", output)
        script.write_bytes(own_script)
        with cache.open("rb"):
            output = invoke(1, "--uninstall")
        assert_fixture(asi.exists() and script.exists() and stamp.exists(), "interrupted uninstall restores files", output)
        output = invoke(0, "--uninstall")
        assert_fixture(not any(path.exists() for path in (asi, script, cache, stamp, mod / "pack.zh-Hans.zip",
                       mod / "LeonidaCatalog.exe")) and (mod / "personal.txt").exists()
                       and [digest(path) for path in protected] == hashes, "uninstall keeps settings and unrelated files", output)
        output = invoke(0, "--rollback")
        assert_fixture(asi.exists() and script.exists() and stamp.read_text().split()[-1] == digest(cache)
                       and latest.read_text().strip() == point, "undo uninstall restores catalog and program", output)
        backup = bin_dir / ".leonida-install" / point / "3.bak"
        original = backup.read_bytes()
        backup.write_text("bad", encoding="utf-8")
        output = invoke(1, "--rollback")
        assert_fixture(digest(asi) == digest(args.build_dir / "LeonidaAudioBridge.asi"), "corrupt backup blocked", output)
        backup.write_bytes(original)
        output = invoke(0, "--rollback")
        assert_fixture(asi.read_text() == "old" and cache.read_text() == "fixture-cache" and not stamp.exists()
                       and not (bin_dir / "scripts/diagnostic.luau").exists()
                       and (mod / "pack.zh-Hans.zip").exists(), "explicit rollback", output)
        (bin_dir / "larp.exe").rename(bin_dir / "vodka.exe")
        write(bin_dir / "launcher-config.json", json.dumps({"paths": {"gameDir": str(args.game)}}))
        output = invoke(0, "--verify")
        assert_fixture("VODKA" in output, "VODKA config", output)
        for path in (mod / "pack.zh-Hans.zip", asi, cache, mod / "LeonidaCatalog.exe", mod / "LeonidaCue.ini", mod / "Display.ini"):
            path.unlink()
        (bin_dir / "vodka.exe").rename(bin_dir / "CustomHost.exe")
        output = invoke(0, "--install", args.pack, target=outer)
        assert_fixture(asi.exists() and stamp.read_text().split()[-1] == digest(cache)
                       and digest(mod / "pack.zh-Hans.zip") == digest(args.pack)
                       and "TestMode=0" in (mod / "LeonidaCue.ini").read_text()
                       and not list(latest.parent.glob("work-*")), "fresh install with external pack and mapping", output)
        output = invoke(0, "--rollback", target=outer)
        assert_fixture(not any(p.exists() for p in (cache, stamp, asi, mod / "pack.zh-Hans.zip")),
                       "fresh install rollback removes new mapping", output)
        (bin_dir / "CustomHost.exe").rename(bin_dir / "vodka.exe")
        write(bin_dir / "larp.exe", "fixture")
        output = invoke(1, "--install")
        assert_fixture(not asi.exists(), "ambiguous runner refused", output)
    finally:
        shutil.rmtree(root, ignore_errors=True)


if __name__ == "__main__":
    main()
