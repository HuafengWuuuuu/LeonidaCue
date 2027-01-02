"""Build the plugin and native test binaries."""
from __future__ import annotations

import argparse
import shutil
import sys
from pathlib import Path

from common import BUILD_DIR, PROJECT_ROOT, configured_path, copy_atomic, find_executable, load_config, run_checked, verify_release_catalog
from installer import build_installer
from install_manifest import CATALOG_ASSET, MANUAL, PACKAGE_FILES, package_manifest
from package_manual import write_catalog_package


def main() -> None:
    parser = argparse.ArgumentParser()
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--test-only", action="store_true", help="Rebuild only the subtitle test")
    mode.add_argument("--plugin-only", action="store_true", help="Build without tests")
    mode.add_argument("--release", action="store_true", help="Stage the app and installer under build/")
    parser.add_argument("--vise", type=Path)
    args = parser.parse_args()
    output = PROJECT_ROOT / "build" if args.release else BUILD_DIR
    config = load_config() if args.release or args.vise is None else {}
    vise = args.vise.resolve() if args.vise else configured_path(config, "vise")
    if not vise or not (vise / "vise.h").is_file():
        raise RuntimeError("Specify --vise <VISE include directory> or set vise in paths.json")
    cl = find_executable("cl.exe")
    output.mkdir(parents=True, exist_ok=True)
    if args.release:
        catalog_inputs = configured_path(config, "catalog") or BUILD_DIR
        bridge_source = "build/LeonidaAudioBridge.asi"
        for entry in MANUAL:
            if not entry.source.startswith("build/") or entry.source == bridge_source:
                continue
            inputs = (catalog_inputs if entry.source in {"build/catalog.bin", "build/catalog.version"}
                      else BUILD_DIR)
            source = entry.input_path(inputs)
            destination = entry.input_path(output)
            if not source.is_file():
                raise RuntimeError(f"缺少发布输入 {source}")
            if source.resolve() != destination.resolve():
                shutil.copy2(source, destination)
        verify_release_catalog(output)
    if not args.test_only:
        if not (output / "catalog.bin").is_file() or not (output / "catalog.version").is_file():
            raise RuntimeError("缺少预构建映射表 build/catalog.bin 或 build/catalog.version")
        # Catalog generation is an explicit developer tool in scripts/catalog.py.
        # Never carry its executable into a normal build directory.
        legacy = output / "LeonidaCatalog.exe"
        if legacy.exists():
            legacy.unlink()
    options = ["/nologo", "/EHsc", "/std:c++20", "/utf-8", "/O2", "/MT", "/W3",
               "/Isrc", "/Ithird_party/minhook/include", f"/I{vise}"]
    if not (args.plugin_only or args.release or args.test_only):
        for header in ("display_config.hpp", "display_panel.hpp", "display_text.hpp",
                       "fonts.hpp", "song_titles.hpp", "lifecycle_gate.hpp", "capture_snapshot.hpp",
                       "live_pool.hpp", "live_radio.hpp", "live_selection.hpp",
                       "dialogue_events.hpp", "dialogue_policy.hpp", "output_native.hpp",
                       "output_notification.hpp", "output_custom.hpp", "overhead_probe.hpp", "overhead.hpp"):
            run_checked([cl, *options, "/TP", "/Zs", PROJECT_ROOT / "src" / header])
    objects: list[Path] = []
    for part in ("buffer", "hook", "trampoline", "hde/hde64"):
        object_path = output / f"mh_{Path(part).name}.obj"
        run_checked([cl, "/nologo", "/c", "/O2", "/MT", "/W3",
                     PROJECT_ROOT / f"third_party/minhook/src/{part}.c",
                     f"/Fo{object_path}"])
        objects.append(object_path)
    if args.plugin_only or args.release:
        units = ["bridge"]
    elif args.test_only:
        units = ["test_subtitles"]
    else:
        units = ["bridge", "test_spatial", "test_level", "test_capture",
                 "test_subtitles", "test_voice", "test_priority", "test_mix",
                 "test_runner", "test_layout", "test_lifecycle", "test_lyrics3d_panel", "test_presets"]
    for unit in units:
        source = PROJECT_ROOT / ("src/bridge.cpp" if unit == "bridge" else f"tests/cpp/{unit}.cpp")
        if unit == "bridge":
            flags = ["/LD", "/link", f"/OUT:{output / 'LeonidaAudioBridge.asi'}",
                     f"/IMPLIB:{output / 'bridge.lib'}"]
        else:
            flags = [f"/Fe{output / (unit + '.exe')}"]
        if unit == "test_lyrics3d_panel":
            flags += ["user32.lib"]
        unit_objects = objects
        if unit in ("test_capture", "test_level", "test_spatial", "test_layout", "test_subtitles"):
            # Only the adapter includes the bridge. Keep it private to this executable.
            name = unit.removeprefix("test_") + "_adapter"
            adapter = output / f"{name}.obj"
            run_checked([cl, *options, "/c", source.with_name(f"{name}.cpp"), f"/Fo{adapter}"])
            unit_objects = [adapter, *objects]
        run_checked([cl, *options, source, *unit_objects, f"/Fo{output / (unit + '.obj')}", *flags])
    if not args.test_only:
        copy_atomic(package_manifest(), output / "vise.mod.json")
        catalog = write_catalog_package(output, output / CATALOG_ASSET)
        build_installer(output, catalog=catalog)
        for entry, source in PACKAGE_FILES:
            if source.source:
                copy_atomic(source.input_path(output), output / entry.destination)
    if args.release:
        app = output / "app"
        if app.exists():
            shutil.rmtree(app)
        for entry in MANUAL:
            destination = app / entry.destination
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(entry.input_path(output), destination)
    print(f"Build output: {output}")


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        raise SystemExit(1)
