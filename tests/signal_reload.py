"""Run from an x64 MSVC shell with a built catalog and the VISE SDK headers."""
import argparse
import shutil
import subprocess
import tempfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--vise", required=True, type=Path)
    parser.add_argument("--build", required=True, type=Path)
    args = parser.parse_args()
    build = args.build.resolve()
    root = Path(__file__).resolve().parents[1]
    source = root / "tests/cpp/test_signal_reload.cpp"
    flags = ["cl", "/nologo", "/EHsc", "/std:c++20", "/utf-8", "/O2", "/MT",
             f"/I{root / 'src'}", f"/I{root / 'third_party/minhook/include'}",
             f"/I{args.vise.resolve()}"]
    objects = [build / f"mh_{unit}.obj" for unit in ("buffer", "hook", "trampoline", "hde64")]
    with tempfile.TemporaryDirectory(dir=build) as temp:
        work = Path(temp)
        subprocess.run([*flags, source, "/Fehost.exe"], cwd=work, check=True)
        probe = [*flags, "/DLC_RELOAD_PROBE"]
        adapter = source.with_name("signal_reload_adapter.cpp")
        subprocess.run([*probe, "/c", adapter, "/Fosignal_reload_adapter.obj"], cwd=work, check=True)
        subprocess.run([*probe, source, "/LD", "signal_reload_adapter.obj", *objects, "/link",
                        "/OUT:shadow1.asi"], cwd=work, check=True)
        shutil.copyfile(work / "shadow1.asi", work / "shadow2.asi")
        cfg = work / "plugins/LeonidaCue"
        cfg.mkdir(parents=True)
        for name in ("catalog.bin", "catalog.version"):
            shutil.copyfile(build / name, cfg / name)
        (cfg / "Levels.ini").write_text("[Levels]\nNpcDb=-37\nNpcEnabled=1\n", encoding="ascii")
        for mode in ("0", "1"):
            (cfg / "LeonidaCue.ini").write_text(f"[LeonidaCue]\nTestMode={mode}\n", encoding="ascii")
            subprocess.run([work / "host.exe", mode, work / "shadow1.asi", work / "shadow2.asi"],
                           cwd=work, check=True, timeout=420)


if __name__ == "__main__":
    main()
