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
from zipfile import ZipFile


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def exercise_packages(root, build, invoke, check) -> None:
    active = Path("packages/leonidacue")
    disabled = Path("packages/.disabled/leonidacue")
    target = root / "VISE 1.3.0"
    (target / "packages").mkdir(parents=True)
    core = target / "vise_core.dll"
    source = root / "VersionedCore.cs"
    source.write_text('[assembly:System.Reflection.AssemblyFileVersion("1.3.0.0")]',
                      encoding="ascii")
    csc = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
    subprocess.run([str(csc), "/nologo", "/target:library", "/platform:x64",
                    f"/out:{core}", str(source)], check=True)

    def tree(directory):
        return {p.relative_to(directory).as_posix(): digest(p)
                for p in directory.rglob("*") if p.is_file()}

    def flat_resources(directory):
        return [(directory / name).is_file()
                for name in ("plugins/LeonidaAudioBridge.asi", "scripts/diagnostic.luau")]

    output = invoke(0, "--install", target, catalog=build / "LeonidaCue-catalog-zh-Hans.zip")
    check(all(flat_resources(target)) and not (target / active).exists(),
          "VISE 1.3.0 with a packages directory installs loose files", output)

    personal = {
        "LeonidaCue.ini": b"\xef\xbb\xbf[LeonidaCue]\r\nPanelHotkey=F10\r\n",
        "Display.ini": "\ufeff[Display]\r\n; 字幕\r\n".encode("utf-16-le"),
        "Levels.ini": b"[Levels]\r\nRadioDb=-40\r\n",
        "Presets.ini": b"; custom layout\r\n",
        **{f"fonts/Custom{n}.ttf": bytes([n, 0, 255]) for n in range(1, 9)},
    }
    catalog = {name: digest(build / name) for name in ("catalog.bin", "catalog.version")}

    for relative in (active, disabled):
        target = root / ("migration " + relative.parent.name)
        target.mkdir()
        shutil.copy2(core, target / core.name)
        package = target / relative
        mod = package / "LeonidaCue"
        flat = target / "plugins/LeonidaCue"
        store = target / ".leonida-install"
        fixtures = {
            "vise.mod.json": (build / "vise.mod.json").read_bytes(),
            "plugins/LeonidaAudioBridge.asi": b"old packaged bridge",
            "scripts/diagnostic.luau": b"-- leonida.bridge.status\r\n",
            "LeonidaCue/THIRD_PARTY_NOTICES.en.md": b"old packaged notice",
            **{f"LeonidaCue/{name}": data for name, data in personal.items()},
        }
        for name, data in fixtures.items():
            file = package / name
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(data)
        for name in catalog:
            shutil.copy2(build / name, mod / name)
        before = tree(package)

        output = invoke(0, "--verify", target)
        check("Catalog ready" in output and "PanelHotkey=F10" in output,
              f"verify reads the {relative} catalog and shortcut", output)

        other = target / (disabled if relative == active else active)
        other.mkdir(parents=True)
        output = invoke(1, "--install", target)
        check("同时存在" in output and tree(package) == before and other.is_dir() and not flat.exists(),
              "simultaneously present package roots block migration", output)
        other.rmdir()

        untracked = mod / "personal-notes.txt"
        untracked.write_bytes(b"keep this")
        output = invoke(1, "--install", target)
        check("无法迁移" in output and untracked.read_bytes() == b"keep this" and not flat.exists(),
              "a file outside the rollback manifest blocks package cleanup", output)
        untracked.unlink()

        flat.mkdir(parents=True)
        conflict = flat / "Levels.ini"
        conflict.write_bytes(b"conflicting loose settings")
        output = invoke(1, "--install", target)
        check("个人文件内容不同" in output and tree(package) == before
              and conflict.read_bytes() == b"conflicting loose settings" and not any(flat_resources(target)),
              f"{relative} migration protects both copies of conflicting personal files", output)
        conflict.write_bytes(personal["Levels.ini"])
        if relative == active:
            for name in catalog:
                (flat / name).write_bytes(b"stale loose catalog fixture")
        flat_before = tree(flat)

        flat_script = target / "scripts/diagnostic.luau"
        flat_script.parent.mkdir()
        flat_script.write_bytes(b"-- third-party script")
        output = invoke(1, "--install", target)
        check("属于其他程序" in output and flat_script.read_bytes() == b"-- third-party script"
              and tree(package) == before and tree(flat) == flat_before,
              "migration keeps an unrelated loose diagnostic script", output)
        flat_script.unlink()

        # A held package file fails deletion after the loose files have been written.
        with (package / "scripts/diagnostic.luau").open("rb"):
            output = invoke(1, "--install", target)
        check("已自动恢复原文件" in output and tree(package) == before
              and tree(flat) == flat_before and not any(flat_resources(target))
              and (store / "pending").read_text() == "" and (store / "latest").read_text() == "",
              f"failed {relative} cleanup automatically restores both layouts", output)

        output = invoke(0, "--install", target)
        check(all(flat_resources(target)) and not package.exists()
              and all((flat / name).read_bytes() == data for name, data in personal.items())
              and all(digest(flat / name) == expected for name, expected in catalog.items()),
              f"migrates {relative} byte for byte and reuses the offline catalog", output)
        output = invoke(0, "--rollback", target)
        check(tree(package) == before and tree(flat) == flat_before and not any(flat_resources(target)),
              f"rollback restores {relative} and preexisting loose files", output)

        output = invoke(0, "--uninstall", target)
        check(not (package / "plugins").exists() and not (package / "scripts").exists()
              and tree(mod) == {name: before[f"LeonidaCue/{name}"] for name in personal},
              f"uninstall prunes empty {relative} directories and keeps personal files", output)
        output = invoke(0, "--rollback", target)
        check(tree(package) == before, f"uninstall rollback restores the {relative} package", output)

    historical = root / "historical migration"
    package = historical / active
    packaged_display = package / "LeonidaCue/Display.ini"
    packaged_display.parent.mkdir(parents=True)
    packaged_display.write_bytes(personal["Display.ini"])
    manifest = package / "vise.mod.json"
    shutil.copy2(build / "vise.mod.json", manifest)
    store = historical / ".leonida-install"
    txid = "c0de" * 8
    backup = store / txid
    backup.mkdir(parents=True)
    shutil.copy2(packaged_display, backup / "8.bak")
    (store / "latest").write_text(txid, encoding="ascii")
    (backup / "manifest.json").write_text(json.dumps({
        "Migration": True, "Removal": False, "DisabledPackage": False,
        "Target": str(historical), "Parent": "", "Items": [
            {"Index": 41, "Before": None, "After": digest(packaged_display)},
            {"Index": 8, "Before": digest(packaged_display), "After": None},
            {"Index": 33, "Before": None, "After": digest(manifest)},
        ],
    }), encoding="ascii")
    (historical / disabled).mkdir(parents=True)
    output = invoke(0, "--rollback", historical)
    check((historical / "plugins/LeonidaCue/Display.ini").read_bytes() == personal["Display.ini"]
          and not tree(package) and (store / "latest").read_text() == "",
          "historical flat-to-package Migration journal still rolls back", output)


def exercise_recovery(target, invoke, check) -> None:
    mod = target / "plugins/LeonidaCue"
    legacy = {
        0: "LeonidaCatalog.exe", 7: "pack.zh-Hans.zip",
        11: "fonts/LXGWWenKaiGBLite-Regular.ttf", 12: "fonts/LXGWWenKaiGBLite-OFL.txt",
        13: "fonts/ChillRoundGothic-Regular.ttf", 14: "fonts/ChillRoundGothic-OFL.txt",
        23: "fonts/MiSans.ttf", 24: "fonts/MicrosoftYaHeiUI.ttf", 25: "fonts/SimSun.ttf",
    }
    managed = {index: mod / path for index, path in legacy.items()}
    managed[2] = target / "scripts/diagnostic.luau"
    managed[6] = mod / "THIRD_PARTY_NOTICES.md"
    untouched = [mod / "LeonidaCue.ini", mod / "Display.ini"]
    untouched.extend(mod / f"fonts/Custom{n}.ttf" for n in range(1, 9))
    for path in [*managed.values(), *untouched]:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"-- leonida.bridge.status\r\n" if path == managed[2] else
                         b"\xff\x00fixture\r\n" + path.name.encode())
    managed[6].unlink()

    def contents(path):
        return path.read_bytes() if path.exists() else None

    before = {index: contents(path) for index, path in managed.items()}
    personal = {path: contents(path) for path in untouched}

    def matches(expected):
        return (all(contents(managed[i]) == value for i, value in expected.items())
                and all(contents(path) == value for path, value in personal.items()))

    store = target / ".leonida-install"
    latest, pending = store / "latest", store / "pending"
    parent = latest.read_text()
    output = invoke(0, "--install")
    txid = latest.read_text()
    manifest = store / txid / "manifest.json"
    original = manifest.read_bytes()
    journal = json.loads(original)
    items = journal["Items"]
    check({entry["Index"] for entry in items} == set(managed)
          and all(contents(managed[i]) is None for i in legacy),
          "upgrade records and removes every legacy file", output)
    after = {index: contents(path) for index, path in managed.items()}
    output = invoke(0, "--rollback")
    check(matches(before) and latest.read_text() == parent and pending.read_text() == "",
          "manual rollback restores legacy files, settings and Custom1–8 byte for byte", output)

    def interrupt(applied, pointer):
        for position, entry in enumerate(items):
            index = entry["Index"]
            value = (after if position < applied else before)[index]
            path = managed[index]
            if value is None:
                path.unlink(missing_ok=True)
            else:
                path.write_bytes(value)
        latest.write_text(pointer)
        pending.write_text(txid)

    for applied in range(len(items) + 1):
        interrupt(applied, parent)
        output = invoke(0, "--rollback")
        check(matches(before) and latest.read_text() == parent and pending.read_text() == "",
              f"recover pending after {applied}/{len(items)} operations", output)
    for applied in (len(items), 1, 0):
        interrupt(applied, txid if applied else parent)
        output = invoke(0, "--rollback")
        check(matches(before) and latest.read_text() == parent and pending.read_text() == "",
              f"resume recovery around latest/pending writes ({applied} live operations)", output)

    interrupt(len(items), txid)
    managed[23].write_bytes(b"external edit")
    output = invoke(1, "--rollback")
    check(matches({**after, 23: b"external edit"}) and pending.read_text() == txid,
          "external edit aborts recovery before changing any files", output)
    interrupt(len(items), txid)
    backup = store / txid / "25.bak"
    saved = backup.read_bytes()
    for invalid in (None, b"corrupt"):
        if invalid is None:
            backup.unlink()
        else:
            backup.write_bytes(invalid)
        output = invoke(1, "--rollback")
        check(matches(after) and pending.read_text() == txid,
              "invalid legacy backup aborts recovery before changing any files", output)
    backup.write_bytes(saved)

    for label, changes in (
        ("out-of-range index", {"Index": 999}),
        ("personal file deletion", {"Index": 8}),
        ("empty deletion", {"Before": None}),
        ("malformed digest", {"After": "bad"}),
    ):
        journal["Items"] = items[:-1] + [{**items[-1], **changes}]
        manifest.write_text(json.dumps(journal), encoding="utf-8")
        output = invoke(1, "--rollback")
        check(matches(after) and pending.read_text() == txid,
              f"{label} aborts recovery before changing any files", output)
    journal["Items"] = items
    journal["Target"] = str(target.parent)
    manifest.write_text(json.dumps(journal), encoding="utf-8")
    output = invoke(1, "--rollback")
    check(matches(after) and pending.read_text() == txid,
          "foreign target aborts recovery before changing any files", output)
    manifest.write_bytes(original)
    output = invoke(0, "--rollback")
    check(matches(before), "recovery succeeds after correcting the journal and backups", output)


def exercise_self_update(root: Path) -> None:
    # Compile the local updater into a console test with deterministic launch
    # failures and real Windows file-sharing locks, without a GitHub request.
    source = root / "SelfUpdateProbe.cs"
    source.write_text(r"""
using System;
using System.IO;
using System.Reflection;
using System.Threading;

static class SelfUpdateProbe {
    static void Check(bool ok,string label){
        if(!ok)throw new Exception(label);
        Console.WriteLine("PASS installer self-update "+label);
    }

    static void CheckCleanup(string root){
        string id=Guid.NewGuid().ToString("N");
        string failed=Path.Combine(root,id);
        Directory.CreateDirectory(Path.Combine(failed,"1.new"));
        File.WriteAllText(Path.Combine(failed,"1.bak"),"backup");
        File.WriteAllText(Path.Combine(failed,"2.new"),"replacement");
        File.WriteAllText(Path.Combine(failed,"manifest.json"),"fixture");
        var journal=new Setup.Journal{Items=new System.Collections.Generic.List<Setup.Entry>{
            new Setup.Entry{Index=1},new Setup.Entry{Index=2}
        }};
        var method=typeof(Setup).GetMethod("DiscardFailed",BindingFlags.Static|BindingFlags.NonPublic);
        var failure=new IOException("primary operation failed");
        try{
            try{throw failure;}
            catch{
                method.Invoke(null,new object[]{root,id,journal});
                throw;
            }
        }catch(IOException e){Check(Object.ReferenceEquals(e,failure),"cleanup preserves the primary error");}
        Check(Directory.Exists(Path.Combine(failed,"1.new"))&&
              !File.Exists(Path.Combine(failed,"1.bak"))&&!File.Exists(Path.Combine(failed,"2.new"))&&
              !File.Exists(Path.Combine(failed,"manifest.json")),"cleanup continues after an undeletable entry");
    }

    static void Main(){
        string root=Path.GetDirectoryName(typeof(SelfUpdateProbe).Assembly.Location);
        string path=Path.Combine(root,"current.exe"),stage=Path.Combine(root,"candidate.tmp");
        Action reset=delegate{
            File.WriteAllText(path,"old");
            File.WriteAllText(stage,"new");
        };
        reset();
        string json="{\"tag_name\":\"v2.0.0\",\"draft\":false,\"prerelease\":false,\"assets\":"+
            "[{\"name\":\"LeonidaInstaller.exe\",\"size\":3,\"digest\":\"sha256:"+Setup.Hash(stage)+"\"}]}";
        var update=InstallerUpdate.Parse(json,new Version(1,0));
        CheckCleanup(root);
        int attempts=0;
        string backup=null;
        update.Replace(path,stage,(next,previous)=>{
            if(++attempts==1)throw new IOException("startup failure");
            backup=previous;
        });
        Check(attempts==2&&File.ReadAllText(path)=="new"&&File.ReadAllText(backup)=="old",
              "transient startup failure is retried");
        File.Delete(backup);

        reset();
        attempts=0;
        try{update.Replace(path,stage,(next,previous)=>{attempts++;throw new IOException("startup failure");});}
        catch(IOException e){Check(e.Message=="startup failure","update preserves launch error");}
        Check(attempts==4&&File.ReadAllText(path)=="old"&&File.ReadAllText(stage)=="new"&&
              Directory.GetFiles(root,"current.exe.*.bak").Length==0,"persistent startup failure restores original");

        using(var held=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read)){
            var release=new Thread(()=>{Thread.Sleep(350);held.Dispose();});
            release.Start();
            try{update.Replace(path,stage,(next,previous)=>backup=previous);}
            finally{release.Join();}
        }
        Check(File.ReadAllText(path)=="new"&&File.ReadAllText(backup)=="old","temporary original-file lock clears");
        File.Delete(backup);

        reset();
        bool refused=false;
        attempts=0;
        using(var held=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read)){
            try{update.Replace(path,stage,(next,previous)=>{attempts++;});}
            catch(IOException e){refused=e.Message.Contains(path);}
        }
        Check(refused&&attempts==0&&File.ReadAllText(path)=="old"&&File.ReadAllText(stage)=="new",
              "persistent original-file lock keeps original in place");

        FileStream blocker=null;
        bool recovery=false;
        try{
            update.Replace(path,stage,(next,previous)=>{
                backup=previous;
                if(blocker==null)blocker=new FileStream(next,FileMode.Open,FileAccess.Read,FileShare.Read);
                throw new IOException("startup failure");
            });
        }catch(InstallerUpdate.RecoveryRequired e){
            recovery=e.Message.Contains(path)&&e.Message.Contains(backup);
        }finally{if(blocker!=null)blocker.Dispose();}
        Check(recovery&&File.ReadAllText(backup)=="old"&&File.ReadAllText(path)=="new",
              "blocked rollback preserves original and reports both recovery paths");
    }
}
""", encoding="utf-8")
    compiler = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
    repo = Path(__file__).resolve().parents[1]
    production = repo / "installer"
    probe = root / "SelfUpdateProbe.exe"
    subprocess.run([str(compiler), "/nologo", "/platform:x64", "/codepage:65001",
                    "/main:SelfUpdateProbe", "/r:System.Web.Extensions.dll", "/r:System.IO.Compression.dll",
                    "/r:System.Windows.Forms.dll", "/r:System.Drawing.dll",
                    f"/resource:{production / 'files.txt'},install-manifest",
                    f"/out:{probe}", str(source), str(repo / "src/catalog/TextFile.cs"),
                    *map(str, sorted(production.glob("*.cs")))],
                   check=True, cwd=root)
    subprocess.run([str(probe)], check=True, cwd=root, timeout=30)


def exercise_font_preview(root: Path, first: Path, replacement: Path) -> None:
    source = root / "FontPreviewProbe.cs"
    source.write_text(r"""
using System;
using System.Collections;
using System.Drawing.Drawing2D;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Windows.Forms;

static class FontPreviewProbe {
    const BindingFlags Instance=BindingFlags.Instance|BindingFlags.NonPublic;
    static object Get(object obj,string name){return obj.GetType().GetField(name,Instance).GetValue(obj);}
    static void Check(bool ok,string label){
        if(!ok)throw new Exception(label);
        Console.WriteLine("PASS installer font preview "+label);
    }
    static GraphicsPath Outline(object preview){return (GraphicsPath)Get(preview,"samplePath");}
    static bool Equal(GraphicsPath a,GraphicsPath b){
        return a.PathTypes.SequenceEqual(b.PathTypes)&&a.PathPoints.SequenceEqual(b.PathPoints);
    }
    [STAThread]
    static void Main(string[] args){
        string picked=Path.Combine(args[0],"picked.ttf");
        File.Copy(args[1],picked);
        using(var form=new InstallerForm()){
            var target=new Runner(Path.GetDirectoryName(picked),"VISE",null,null);
            typeof(InstallerForm).GetField("Target",Instance).SetValue(form,target);
            typeof(InstallerForm).GetField("ready",Instance).SetValue(form,true);
            var queue=typeof(InstallerForm).GetMethod("QueueFont",Instance);
            var pending=(IList)typeof(InstallerForm).GetMethod("PendingFonts",Instance).Invoke(form,null);
            var list=(ComboBox)Get(form,"fontList");
            var status=(Label)Get(form,"status");
            var preview=Get(form,"preview");
            using(var defaultOutline=(GraphicsPath)Outline(preview).Clone()){
                queue.Invoke(form,new object[]{picked});
                Check(pending.Count==1&&Outline(preview).PointCount>0&&
                      (string)Get(pending[0],"Digest")==Setup.Hash(picked),"first import prepares the selected outline");
                using(var original=(GraphicsPath)Outline(preview).Clone()){
                    queue.Invoke(form,new object[]{picked});
                    Check(pending.Count==1&&Equal(original,Outline(preview))&&
                          status.Text=="列表中已有相同内容的字体。","duplicate keeps the selected outline");
                    File.Copy(args[2],picked,true);
                    list.SelectedIndex=0;
                    list.SelectedIndex=1;
                    Check(!Equal(original,Outline(preview)),"reselection reads replacement at the same path");
                }
                File.WriteAllBytes(picked,new byte[0]);
                list.SelectedIndex=0;
                list.SelectedIndex=1;
                Check(Equal(defaultOutline,Outline(preview)),"empty input shows the default outline");
                queue.Invoke(form,new object[]{picked});
                Check(pending.Count==1&&Equal(defaultOutline,Outline(preview)),"invalid import leaves selection intact");
            }
        }
    }
}
""", encoding="utf-8")
    compiler = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
    repo = Path(__file__).resolve().parents[1]
    probe = root / "FontPreviewProbe.exe"
    subprocess.run([str(compiler), "/nologo", "/platform:x64", "/codepage:65001",
                    "/main:FontPreviewProbe", "/r:System.Web.Extensions.dll", "/r:System.IO.Compression.dll",
                    "/r:System.Windows.Forms.dll", "/r:System.Drawing.dll",
                    f"/resource:{repo / 'installer/files.txt'},install-manifest",
                    f"/resource:{repo / 'runtime/diagnostic.luau'},file1",
                    f"/resource:{repo / 'third_party/fonts/NotoSansSC-Regular.otf'},file9",
                    f"/resource:{repo / 'third_party/fonts/NotoSansSC-Bold.otf'},file11",
                    f"/out:{probe}", str(source), str(repo / "src/catalog/TextFile.cs"),
                    *map(str, sorted((repo / "installer").glob("*.cs")))],
                   check=True, cwd=root)
    subprocess.run([str(probe), str(root), str(first), str(replacement)],
                   check=True, cwd=root, timeout=30)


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

    def invoke(expected: int, action: str, target_path: Path = target, *,
               key: str | None = None, fonts: tuple[Path, ...] = (), catalog: Path | None = None) -> str:
        environment = dict(os.environ)
        environment["LEONIDA_CUE_OFFLINE"] = "1"
        if action == "--install" and catalog is None:
            # These cases must reuse the installed catalog. Fail locally if reuse regresses.
            catalog = root / "unexpected-download.zip"
        result = subprocess.run(
            [str(exe), "--target", str(target_path), action, *(["--hotkey", key] if key is not None else []),
             *(["--catalog", str(catalog)] if catalog is not None else []),
             *(arg for font in fonts for arg in ("--font", str(font)))],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=environment, timeout=180,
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
        check("VISE" in output and "0.7.1" in output and "Catalog required" in output,
              "DLL-first discovery without game directory", output)

        bad = root / "bad catalog"
        bad.mkdir()
        bad_bin = bad / "catalog.bin"
        shutil.copyfile(args.build_dir / "catalog.bin", bad_bin)
        output = invoke(1, "--install", catalog=bad_bin)
        check("catalog.version" in output and not (target / ".leonida-install").exists(),
              "missing version file is rejected before starting the transaction", output)
        bad_stamp = bad / "catalog.version"
        bad_stamp.write_text("wrong profile checksum", encoding="ascii")
        output = invoke(1, "--install", catalog=bad_bin)
        check("版本不匹配" in output and not (target / ".leonida-install").exists(),
              "wrong catalog version is rejected before starting the transaction", output)
        shutil.copyfile(args.build_dir / "catalog.version", bad_stamp)
        with bad_bin.open("r+b") as stream:
            original = stream.read(1)
            stream.seek(0)
            stream.write(bytes([original[0] ^ 1]))
        output = invoke(1, "--install", catalog=bad_bin)
        check("SHA-256" in output and not (target / ".leonida-install").exists(),
              "tampered catalog.bin is rejected before starting the transaction", output)
        bad_zip = bad / "bad.zip"
        with ZipFile(bad_zip, "w") as archive:
            archive.writestr("catalog.bin", b"fixture")
        output = invoke(1, "--install", catalog=bad_zip)
        check("catalog.version" in output and not (target / ".leonida-install").exists(),
              "incomplete catalog ZIP is rejected before starting the transaction", output)

        output = invoke(0, "--install", catalog=args.build_dir / "LeonidaCue-catalog-zh-Hans.zip")
        mod = target / "plugins/LeonidaCue"
        catalog = mod / "catalog.bin"
        stamp = mod / "catalog.version"
        titles = mod / "song-titles.tsv"
        asi = target / "plugins/LeonidaAudioBridge.asi"
        script = target / "scripts/diagnostic.luau"
        check(catalog.is_file() and stamp.is_file() and titles.is_file() and
              asi.is_file() and script.is_file(),
              "install imports the catalog ZIP and installs bundled song titles", output)
        repo = Path(__file__).resolve().parents[1]
        for row in (repo / "installer/files.txt").read_text(encoding="utf-8").splitlines():
            if not row or row.startswith("#"):
                continue
            kind, destination, *sources = row.split("\t")
            if kind not in {"payload", "config"}:
                continue
            source = sources[0]
            expected = (args.build_dir / source.removeprefix("build/") if source.startswith("build/")
                        else repo / source)
            check(digest(target / destination) == digest(expected), f"manifest resource {destination}", output)
        check(digest(titles) == digest(args.build_dir / "song-titles.tsv"),
              "installer and staged song titles are identical", output)
        check(stamp.read_text(encoding="utf-8").split()[-1] == digest(catalog),
              "catalog checksum is recorded", output)

        legacy = mod / "LeonidaCatalog.exe"
        legacy.write_bytes(b"legacy helper")
        catalog_times = catalog.stat().st_mtime_ns, stamp.stat().st_mtime_ns
        output = invoke(0, "--install")
        check(not legacy.exists(), "install removes legacy catalog helper", output)
        check((catalog.stat().st_mtime_ns, stamp.stat().st_mtime_ns) == catalog_times and
              all(entry["Index"] not in {9, 10} for entry in json.loads(
                  (target / ".leonida-install" / (target / ".leonida-install/latest").read_text() /
                   "manifest.json").read_bytes())["Items"]),
              "matching catalog is reused without downloading, rewriting or journaling", output)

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
        for encoding, bom in (("utf-8-sig", b""), ("utf-16-le", b"\xff\xfe"),
                              ("utf-16-be", b"\xfe\xff"), ("gbk", b"")):
            original = "[Other]\nPanelHotkey=F8\n[LeonidaCue]\n; 注释\nPanelHotkey=F11\nTestMode=1"
            settings.write_bytes(bom + original.encode(encoding))
            output = invoke(0, "--install", key="alt+m")
            check(settings.read_bytes() == bom + original.replace("=F11", "=Alt+M").encode(encoding),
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
        output = invoke(0, "--install", core, catalog=args.build_dir / "catalog.bin")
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
        script.parent.rmdir()
        output = invoke(0, "--rollback")
        check(asi.exists() and script.exists() and catalog.exists(),
              "rollback restores installed files", output)

        invalid = root / "invalid"
        invalid.mkdir()
        (invalid / "vise_core.dll").write_bytes(b"not a PE module")
        output = invoke(1, "--verify", invalid)
        check("VISE" in output or "未找到" in output,
              "invalid VISE core rejected", output)

        windows_fonts = Path(os.environ["WINDIR"]) / "Fonts"
        font_a, font_b, font_collection = (
            source_fonts / fixture if (source_fonts / fixture).is_file() else windows_fonts / fallback
            for fixture, fallback in (
                ("MiSans.ttf", "arial.ttf"),
                ("ChillRoundGothic-Regular.ttf", "times.ttf"),
                ("MicrosoftYaHeiUI.ttf", "cambria.ttc"),
            )
        )
        exercise_font_preview(root, font_a, font_b)
        picked = root / "font source" / "picked.ttf"
        picked.parent.mkdir()
        shutil.copy2(font_a, picked)
        custom = minimal / "plugins/LeonidaCue/fonts"
        first = custom / "Custom1.ttf"
        second = custom / "Custom2.ttf"
        output = invoke(0, "--verify", minimal, fonts=(picked, picked))
        check("New plugins/LeonidaCue/fonts/Custom1.ttf" in output and
              "Custom2.ttf" not in output and not first.exists(),
              "font verify deduplicates a repeated source without writing", output)
        alias = root / "font junction"
        link = subprocess.run(["cmd.exe", "/d", "/c", "mklink", "/J", str(alias), str(picked.parent)],
                              capture_output=True)
        check(link.returncode == 0, "create font junction fixture", str(link.stderr))
        try:
            output = invoke(1, "--verify", minimal, fonts=(alias / picked.name,))
            check(not first.exists(), "font verify rejects a junction parent", output)
        finally:
            alias.rmdir()
        collection = root / "collection.ttc"
        shutil.copy2(font_collection, collection)
        output = invoke(0, "--verify", minimal, fonts=(collection,))
        check("New plugins/LeonidaCue/fonts/Custom1.ttf" in output and not first.exists(),
              "font verify accepts a TrueType collection", output)
        shutil.copy2(font_b, picked)
        output = invoke(0, "--install", minimal, fonts=(picked, picked), catalog=args.build_dir / "catalog.bin")
        check(first.read_bytes() == picked.read_bytes() and not second.exists(),
              "font install rereads and validates replacement at the verified path", output)
        output = invoke(0, "--verify", minimal, fonts=(picked,))
        check("Custom2.ttf" not in output, "installed content is deduplicated", output)
        picked.write_bytes(b"\0" * 12)
        output = invoke(1, "--install", minimal, fonts=(picked,))
        check(first.read_bytes() == font_b.read_bytes() and
              not second.exists(), "font install rejects a replaced invalid source", output)
        old_font = first.read_bytes()
        first.write_bytes(b"external edit")
        output = invoke(1, "--rollback", minimal)
        check(first.read_bytes() == b"external edit", "font rollback refuses an outside edit", output)
        first.write_bytes(old_font)
        output = invoke(0, "--rollback", minimal)
        check(not first.exists() and not second.exists(), "font rollback removes only staged additions", output)

        exercise_recovery(target, invoke, check)
        exercise_packages(root, args.build_dir, invoke, check)

        def verify_native(data: bytes, ready: bool, label: str) -> None:
            native.write_bytes(data)
            output = invoke(0, "--verify")
            check(("natives.1.0.2.1.json" not in output) == ready and native.read_bytes() == data,
                  label, output)

        header = '{"build":"1.0.2.1","natives":[{}],"padding":"'
        verify_native((header + 'a' * (3 * 1024 * 1024) + '"}').encode(),
                      True, "valid large ASCII profile")
        verify_native((header + '中' * 600_000 + '"}').encode("utf-16"),
                      True, "valid UTF-16 profile with BOM")
        verify_native((header + '中' * (3 * 1024 * 1024) + '"}').encode(),
                      False, "multibyte profile above byte limit")
        verify_native((header + 'a' * (8 * 1024 * 1024) + '"}').encode(),
                      False, "ASCII profile above byte limit")
        native.write_bytes(original_native)

        crowded = root / "broad selection"
        crowded.mkdir()
        shutil.copy2(core, crowded / core.name)
        for i in range(2048):
            (crowded / str(i)).mkdir()
        output = invoke(1, "--list", crowded)
        check("选择" in output and "vise_core.dll" in output and str(crowded) in output and "VISE   ·" not in output,
              "scan budget reports direct DLL selection without listing partial matches", output)
        output = invoke(0, "--verify", crowded / core.name)
        check(str(crowded) in output and "OK --verify" in output,
              "direct DLL selection bypasses the directory scan", output)

        system_marker = target / "System.exe"
        system_marker.touch()  # Runner checks the system process by name. This file is never executed.
        before = digest(settings)
        output = invoke(0, "--install", key="F10")
        check(digest(settings) != before, "unreadable unrelated process allows installation", output)
        system_marker.unlink()

        exercise_self_update(root)
    finally:
        shutil.rmtree(root, ignore_errors=True)


if __name__ == "__main__":
    main()
