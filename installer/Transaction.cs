using System;
using System.IO;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Security.Cryptography;
using System.Threading;
using System.Web.Script.Serialization;

internal static partial class Setup {
    internal static readonly string[] Files=InstallManifest.Files;
    const int UserFonts=15;
    static readonly int[] LegacyCleanup=InstallManifest.Legacy;
    // Disable the ASI before removing its resources.
    static readonly int[] RemovalFiles=new[]{3,InstallManifest.PackageIndex(3)}.Concat(
        Enumerable.Range(0,Files.Length).Where(i=>InstallManifest.LogicalIndex(i)!=3&&
            (InstallManifest.Kind(i)=="payload"||InstallManifest.Kind(i)=="legacy"))).ToArray();
    static readonly int[] PersonalFiles=new[]{4,8}.Concat(InstallManifest.Flat.Where(i=>
        InstallManifest.Kind(i)=="user"&&i!=8)).ToArray();
    const string Store=".leonida-install";
    static readonly UTF8Encoding Utf8=new UTF8Encoding(false,true);
    internal static void Change(Runner runner,bool rollback,Action<string> progress=null,string[] fonts=null,
                                string hotkey=null,string catalogPath=null,Action<int> downloadProgress=null,
                                CancellationToken cancel=default(CancellationToken)){
        runner.Stopped();
        if(progress==null)progress=Console.WriteLine;
        if(rollback){Commit(runner,true,false,progress);return;}
        progress(Runner.Requirement);
        string warning=runner.CheckHost();
        if(warning!="")progress(warning);
        CheckState(runner);
        progress("正在检查字幕库…");
        using(var catalog=CatalogPackage.Acquire(runner,catalogPath,downloadProgress,cancel)){
            cancel.ThrowIfCancellationRequested();
            Commit(runner,false,false,progress,fonts,hotkey,catalog);
        }
    }
    internal static void Uninstall(Runner runner,Action<string> progress=null){
        Commit(runner,false,true,progress??Console.WriteLine);
    }
    internal static string Hash(string path){
        using(var file=File.OpenRead(path))using(var h=SHA256.Create())
            return BitConverter.ToString(h.ComputeHash(file)).Replace("-","").ToLowerInvariant();
    }
    static string Digest(byte[] data){
        using(var h=SHA256.Create())return BitConverter.ToString(h.ComputeHash(data)).Replace("-","").ToLowerInvariant();
    }
    internal static void Safe(string path){
        for(string part=Path.GetFullPath(path);part!=null;part=Path.GetDirectoryName(part)){
            try{
                if((File.GetAttributes(part)&FileAttributes.ReparsePoint)!=0)throw new IOException("拒绝写入链接目录或文件 "+part);
            }catch(FileNotFoundException){}catch(DirectoryNotFoundException){}
        }
    }
    static string Snapshot(string path){
        Safe(path);
        if(Directory.Exists(path))throw new IOException("文件路径被目录占用 "+path);
        return File.Exists(path)?Hash(path):null;
    }
    static byte[] ReadVerified(string path,string expected){
        byte[] data=File.ReadAllBytes(path);
        if(Digest(data)!=expected)throw new IOException("文件已变化，请重新检查。 "+path);
        return data;
    }
    static Dictionary<int,byte[]> InstallData(Runner runner,bool migrate,bool disabled,string[] fonts,
                                               string hotkey,Dictionary<int,string> observed){
        var data=new Dictionary<int,byte[]>();
        if(migrate){
            foreach(int flat in PersonalFiles){
                int index=InstallManifest.PackageIndex(flat);
                string original=runner.FileAt(index,disabled);
                string source=Snapshot(original);
                observed[index]=source;
                if(source==null)continue;
                string destination=runner.FileAt(flat), current=Snapshot(destination);
                if(current!=null&&current!=source)
                    throw new IOException("散装与整包的个人文件内容不同，迁移已停止。 "+destination+" / "+original);
                observed[flat]=current;
                data[flat]=ReadVerified(original,source);
            }
        }
        const int config=4;
        if(!observed.ContainsKey(config))observed[config]=Snapshot(runner.FileAt(config));
        foreach(int index in InstallManifest.Flat){
            if(!InstallManifest.IsResource(index)||InstallManifest.IsCatalog(index)||data.ContainsKey(index))continue;
            // Existing settings, comments and encoding are left byte-for-byte intact.
            if(index==config&&observed[config]!=null)continue;
            using(var s=InstallManifest.Open(index)){
                if(s==null||s.Length==0)throw new IOException("安装文件不完整 "+Files[index]);
                using(var reader=new BinaryReader(s)){
                    byte[] bytes=reader.ReadBytes(checked((int)s.Length));
                    if(bytes.Length!=s.Length)throw new IOException("安装文件不完整 "+Files[index]);
                    data[index]=bytes;
                }
            }
        }
        if(hotkey!=null){
            byte[] ini;
            if(!data.TryGetValue(config,out ini))ini=ReadVerified(runner.FileAt(config),observed[config]);
            data[config]=PanelHotkey.Update(ini,hotkey);
        }
        ImportFonts(runner,data,fonts,observed);
        return data;
    }
    public class Entry {
        public Entry(){Index=-1;}
        public int Index {get;set;}
        public string Before {get;set;}
        public string After {get;set;}
    }
    public class Journal {
        public bool Removal {get;set;}
        // Migration is the historical flat-to-package direction.
        public bool Migration {get;set;}
        public bool PackagedToFlat {get;set;}
        public bool DisabledPackage {get;set;}
        public string Target {get;set;}
        public string Parent {get;set;}
        public List<Entry> Items {get;set;}
    }
    static string ReadId(string dir,string slot){
        string file=Path.Combine(dir,slot);
        if(Snapshot(file)==null)return "";
        string id=File.ReadAllText(file);
        Guid value;
        if(id!=""&&!Guid.TryParseExact(id,"N",out value))throw new IOException("回滚编号无效。");
        return id;
    }
    static void Replace(string src,string dest){
        Safe(dest);
        if(File.Exists(dest))File.Replace(src,dest,null);
        else File.Move(src,dest);
    }
    static void Point(string folder,string name,string id){
        string tmp=Path.Combine(folder,Guid.NewGuid().ToString("N")+".tmp");
        bool created=false;
        try{
            using(var stream=new FileStream(tmp,FileMode.CreateNew,FileAccess.Write)){
                created=true;
                var bytes=Utf8.GetBytes(id);stream.Write(bytes,0,bytes.Length);stream.Flush(true);
            }
            Replace(tmp,Path.Combine(folder,name));
        }finally{if(created)Cleanup(()=>File.Delete(tmp));}
    }
    internal static void Cleanup(Action action){
        try{action();}catch(IOException){}catch(UnauthorizedAccessException){}
    }
    internal static void CheckState(Runner runner){
        string dir=runner.At(Store);
        Safe(dir);
        if(ReadId(dir,"pending")!="")throw new IOException("上次安装意外中断，请先回滚。");
    }
    internal static bool CanRestore(Runner runner){
        if(runner==null)return false;
        try{
            string dir=runner.At(Store);
            return ReadId(dir,"pending")!=""||ReadId(dir,"latest")!="";
        }catch(IOException){return false;}catch(UnauthorizedAccessException){return false;}
    }
    static bool ValidDigest(string value){
        return value==null||(value.Length==64&&value.All(c=>(c>='0'&&c<='9')||(c>='a'&&c<='f')));
    }
    static bool ValidEntry(Entry item,Journal journal){
        if(item==null||item.Index<0||item.Index>=Files.Length||item.Before==item.After||
           !ValidDigest(item.Before)||!ValidDigest(item.After))return false;
        if(journal.Removal)return item.After==null&&RemovalFiles.Contains(item.Index);
        if(journal.PackagedToFlat&&InstallManifest.IsPackaged(item.Index))return item.After==null;
        if(item.After==null)return LegacyCleanup.Contains(item.Index)||
            (journal.Migration&&!InstallManifest.IsPackaged(item.Index));
        // Earlier installers also wrote the legacy resources. Custom slots
        // are only populated when empty, and Display.ini is player-owned.
        if(InstallManifest.Kind(item.Index)=="user")
            return item.Before==null&&(InstallManifest.IsPackaged(item.Index)||
                (journal.PackagedToFlat&&PersonalFiles.Contains(item.Index))||
                (item.Index>=UserFonts&&item.Index<UserFonts+UserFontCount));
        return InstallManifest.IsResource(item.Index)||LegacyCleanup.Contains(item.Index);
    }
    static void Restore(Runner runner,string dir,string id,bool interrupted){
        string folder=Path.Combine(dir,id), manifest=Path.Combine(folder,"manifest.json");
        Safe(manifest);
        var journal=new JavaScriptSerializer().Deserialize<Journal>(File.ReadAllText(manifest));
        Guid parent;
        string latest=ReadId(dir,"latest");
        if(journal==null||!String.Equals(journal.Target,runner.Root,StringComparison.OrdinalIgnoreCase)||
            (journal.Parent!=""&&!Guid.TryParseExact(journal.Parent,"N",out parent))||
            String.Equals(journal.Parent,id,StringComparison.OrdinalIgnoreCase)||
            (latest!=id&&(!interrupted||latest!=journal.Parent))||
            (journal.PackagedToFlat&&(journal.Migration||journal.Removal))||
            journal.Items==null||journal.Items.Count==0||journal.Items.Count>Files.Length)
            throw new IOException("回滚记录与所选目录不符。");
        var seen=new HashSet<int>();
        bool restorePackage=false;
        foreach(var item in journal.Items){
            if(!ValidEntry(item,journal)||!seen.Add(item.Index))
                throw new IOException("回滚项目无效。");
            string current=Snapshot(runner.FileAt(item.Index,journal.DisabledPackage));
            if(current!=item.After && current!=item.Before)throw new IOException("文件已被外部修改，保留现状 "+Files[item.Index]);
            if(InstallManifest.IsPackaged(item.Index)&&(!journal.PackagedToFlat||current!=item.Before))
                restorePackage=true;
            if(item.Before!=null && Snapshot(Path.Combine(folder,item.Index+".bak"))!=item.Before)
                throw new IOException("备份缺失或损坏 "+Files[item.Index]);
        }
        bool opposite=journal.PackagedToFlat?runner.HasPackage(!journal.DisabledPackage):
            InstallManifest.Packaged.Any(i=>File.Exists(runner.FileAt(i,!journal.DisabledPackage)));
        if(opposite&&restorePackage)
            throw new IOException("请先将 Leonida Cue 包恢复到操作前的启用状态。");
        if(!interrupted)Point(dir,"pending",id);
        foreach(var item in journal.Items.AsEnumerable().Reverse()){
            string dest=runner.FileAt(item.Index,journal.DisabledPackage), current=Snapshot(dest);
            if(current==item.Before)continue;
            if(current!=item.After)throw new IOException("回滚期间文件发生变化 "+dest);
            if(item.Before==null)File.Delete(dest);
            else{
                string tmp=Path.Combine(folder,Guid.NewGuid().ToString("N")+".tmp");
                try{
                    File.Copy(Path.Combine(folder,item.Index+".bak"),tmp);
                    if(Hash(tmp)!=item.Before)throw new IOException("备份校验失败。");
                    if(Snapshot(dest)!=item.After)throw new IOException("回滚期间文件发生变化 "+dest);
                    Directory.CreateDirectory(Path.GetDirectoryName(dest));
                    Replace(tmp,dest);
                }finally{Cleanup(()=>File.Delete(tmp));}
            }
            if(Snapshot(dest)!=item.Before)throw new IOException("恢复校验失败 "+dest);
        }
        Point(dir,"latest",journal.Parent);
        Point(dir,"pending","");
        if(journal.Migration||journal.PackagedToFlat)CleanupFlatFolders(runner);
    }
    static string HostState(Runner runner){
        var files=new[]{"launcher-config.json","vise.ini","vise_core.dll",
            "xinput1_4.dll","plugins/vise-luau.asi","bindings.ini","../game-dir.txt","../options.ini"};
        // Include the launcher's own entry files in the read-only integrity check.
        var entries=Directory.EnumerateFiles(runner.Root,"launch.*").OrderBy(p=>p,StringComparer.OrdinalIgnoreCase);
        return String.Join("|",files.Select(n=>File.Exists(runner.At(n))?Hash(runner.At(n)):"-")
            .Concat(entries.Select(path=>Path.GetFileName(path)+"="+Hash(path))));
    }
    static bool OwnedScript(Runner runner,int index,bool disabled,bool required,Dictionary<int,string> observed){
        string path=runner.FileAt(index,disabled);
        string old=Snapshot(path);
        observed[index]=old;
        if(old==null)return false;
        using(var buffer=new MemoryStream(ReadVerified(path,old)))
        using(var reader=new StreamReader(buffer)){
            if(reader.ReadToEnd().Contains("leonida.bridge.status"))return true;
        }
        if(required)throw new IOException("diagnostic.luau 属于其他程序，已保留原文件。请先确认文件归属。 "+path);
        return false;
    }
    static void CleanupFlatFolders(Runner runner){
        foreach(string name in new[]{"plugins/LeonidaCue/fonts","plugins/LeonidaCue"}){
            string path=runner.At(name);
            Cleanup(()=>{
                Safe(path);
                if(Directory.Exists(path))Directory.Delete(path);
            });
        }
    }
    static List<string> PackageFolders(Runner runner,bool disabled,bool migrating){
        var folders=new List<string>();
        string root=runner.At(disabled?InstallManifest.DisabledRoot:InstallManifest.PackageRoot);
        if(!Directory.Exists(root))return folders;
        var known=new HashSet<string>(InstallManifest.Packaged.Select(i=>Path.GetFullPath(runner.FileAt(i,disabled))),
            StringComparer.OrdinalIgnoreCase);
        var pending=new Stack<string>();
        pending.Push(root);
        while(pending.Count>0){
            string folder=pending.Pop();
            Safe(folder);
            folders.Add(folder);
            if(migrating)
                foreach(string file in Directory.EnumerateFiles(folder))
                    if(!known.Contains(Path.GetFullPath(file)))
                        throw new IOException("旧 Leonida Cue 包内有无法迁移的文件，请先移出该文件。 "+file);
            foreach(string child in Directory.EnumerateDirectories(folder)){
                if((File.GetAttributes(child)&FileAttributes.ReparsePoint)==0)pending.Push(child);
                else if(migrating)throw new IOException("旧 Leonida Cue 包内有链接目录，请先移出该目录。 "+child);
            }
        }
        return folders;
    }
    static void RemovePackageFolders(List<string> folders,bool migrating){
        // The traversal lists each parent before its children.
        for(int i=folders.Count-1;i>=0;i--){
            string folder=folders[i];
            Action remove=()=>{
                Safe(folder);
                if(Directory.Exists(folder))Directory.Delete(folder);
            };
            if(migrating)remove();
            else Cleanup(remove);
        }
    }
    static void AddDeletion(Runner runner,Journal journal,int index,Dictionary<int,string> observed){
        string old=Snapshot(runner.FileAt(index,journal.DisabledPackage)), expected;
        if(observed.TryGetValue(index,out expected)&&old!=expected)
            throw new IOException("文件已变化，请重新检查。 "+Files[index]);
        if(old!=null)journal.Items.Add(new Entry{Index=index,Before=old});
    }
    static void Commit(Runner runner,bool rollback,bool remove,Action<string> progress,string[] fonts=null,
                       string hotkey=null,CatalogPackage catalog=null){
        runner.Stopped();
        string dir=runner.At(Store);
        Safe(dir);
        foreach(string file in Files)Safe(runner.At(file));
        foreach(int index in InstallManifest.Packaged)Safe(runner.FileAt(index,true));
        if(remove&&!runner.Installed&&!File.Exists(runner.At(Files[0]))&&
           !runner.HasPackage(false)&&!runner.HasPackage(true))
            throw new IOException("未找到已安装的 Leonida Cue。");
        if(!rollback){CheckState(runner);}
        else if(!Directory.Exists(dir))throw new IOException("此目录还没有回滚点。");
        Directory.CreateDirectory(dir);
        string gate=Path.Combine(dir,"lock");
        Safe(gate);
        using(var handle=new FileStream(gate,FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.None,1,FileOptions.DeleteOnClose)){
            string previous=ReadId(dir,"latest"), pending=ReadId(dir,"pending");
            if(rollback){
                if(pending==""&&previous=="")throw new IOException("此目录还没有回滚点。");
                Restore(runner,dir,pending!=""?pending:previous,pending!="");
                return;
            }
            CheckState(runner);
            string id=Guid.NewGuid().ToString("N");
            bool disabled=runner.PackageDisabled(), migrate=!remove&&runner.HasPackage(disabled);
            var packageFolders=PackageFolders(runner,disabled,migrate);
            var observed=new Dictionary<int,string>();
            bool flatScriptRequired=!remove||File.Exists(runner.FileAt(3))||File.Exists(runner.FileAt(0));
            bool ownsFlatScript=OwnedScript(runner,2,false,flatScriptRequired,observed);
            if(remove||migrate)OwnedScript(runner,InstallManifest.PackageIndex(2),disabled,true,observed);
            var journal=new Journal{Target=runner.Root,Parent=previous,Removal=remove,PackagedToFlat=migrate,
                DisabledPackage=disabled,Items=new List<Entry>()};
            var destinations=new Dictionary<int,string>();
            var data=remove?new Dictionary<int,byte[]>():InstallData(runner,migrate,disabled,fonts,hotkey,observed);
            if(remove){
                foreach(int i in RemovalFiles.Where(i=>i!=2||ownsFlatScript))AddDeletion(runner,journal,i,observed);
            }else{
                progress("正在核对安装文件…");
                var catalogIndices=new[]{InstallManifest.CatalogFile,InstallManifest.CatalogVersion};
                if(migrate&&observed[4]!=null)destinations[4]=observed[4];
                foreach(int i in data.Keys.Concat(catalogIndices)
                    .OrderBy(index=>index==3?Files.Length:index)){
                    string old=Snapshot(runner.FileAt(i)), expected;
                    if(observed.TryGetValue(i,out expected)&&old!=expected)
                        throw new IOException("文件已变化，请重新检查。 "+Files[i]);
                    string next;
                    if(InstallManifest.IsCatalog(i)){
                        next=CatalogPackage.Metadata(i).sha256.ToLowerInvariant();
                        if(migrate){
                            int legacy=InstallManifest.PackageIndex(i);
                            if(String.Equals(Path.GetFullPath(catalog.Source(i)),Path.GetFullPath(runner.FileAt(legacy,disabled)),
                                             StringComparison.OrdinalIgnoreCase))
                                observed[legacy]=next;
                        }
                    }else next=Digest(data[i]);
                    if(migrate)destinations[i]=next;
                    if(old!=next)journal.Items.Add(new Entry{Index=i,Before=old,After=next});
                }
                foreach(int i in LegacyCleanup)AddDeletion(runner,journal,i,observed);
                if(migrate)
                    foreach(int i in InstallManifest.Packaged)AddDeletion(runner,journal,i,observed);
            }
            if(journal.Items.Count!=0){
                progress(remove?"正在备份并卸载插件…":"正在安装并校验文件…");
                try{Apply(runner,dir,id,data,journal,destinations,catalog,packageFolders);}
                catch{
                    // Keep recovery data whenever the pointer state cannot be verified.
                    Cleanup(()=>DiscardFailed(dir,id,journal));
                    throw;
                }
            }else if(migrate)RemovePackageFolders(packageFolders,true);
            if(remove)RemovePackageFolders(packageFolders,false);
        }
    }
    static void DiscardFailed(string dir,string id,Journal journal){
        string failed=Path.Combine(dir,id);
        if(!Directory.Exists(failed)||ReadId(dir,"pending")==id||ReadId(dir,"latest")==id)return;
        foreach(var item in journal.Items){
            Cleanup(()=>File.Delete(Path.Combine(failed,item.Index+".new")));
            Cleanup(()=>File.Delete(Path.Combine(failed,item.Index+".bak")));
        }
        Cleanup(()=>File.Delete(Path.Combine(failed,"manifest.json")));
        Cleanup(()=>Directory.Delete(failed));
    }
    static void Apply(Runner runner,string dir,string id,Dictionary<int,byte[]> data,Journal journal,
                      Dictionary<int,string> destinations,CatalogPackage catalog,List<string> packageFolders){
        string host=HostState(runner),folder=Path.Combine(dir,id);
        Directory.CreateDirectory(folder);
        // Stage and validate every replacement and backup before touching the first live file.
        foreach(var item in journal.Items){
            string dest=runner.FileAt(item.Index,journal.DisabledPackage), stem=Path.Combine(folder,item.Index.ToString());
            if(item.Before!=null){
                File.Copy(dest,stem+".bak");
                if(Hash(stem+".bak")!=item.Before)throw new IOException("备份校验失败 "+dest);
            }
            if(journal.Removal||item.After==null)continue;
            if(InstallManifest.IsCatalog(item.Index))File.Copy(catalog.Source(item.Index),stem+".new");
            else File.WriteAllBytes(stem+".new",data[item.Index]);
            if(Hash(stem+".new")!=item.After)throw new IOException("暂存校验失败 "+dest);
        }
        File.WriteAllText(Path.Combine(folder,"manifest.json"),new JavaScriptSerializer().Serialize(journal),Utf8);
        runner.Stopped();
        Point(dir,"pending",id);
        try{
            bool migrationVerified=false;
            foreach(var item in journal.Items){
                if(journal.PackagedToFlat&&item.After==null&&InstallManifest.IsPackaged(item.Index)&&!migrationVerified){
                    if(runner.HasPackage(!journal.DisabledPackage))
                        throw new IOException("安装期间 Leonida Cue 包的启用状态发生变化。");
                    foreach(var pair in destinations)
                        if(Snapshot(runner.FileAt(pair.Key))!=pair.Value)
                            throw new IOException("迁移校验失败 "+Files[pair.Key]);
                    migrationVerified=true;
                }
                string dest=runner.FileAt(item.Index,journal.DisabledPackage);
                if(Snapshot(dest)!=item.Before)throw new IOException("安装期间文件发生变化 "+dest);
                if(journal.Removal||item.After==null)File.Delete(dest);
                else{
                    Directory.CreateDirectory(Path.GetDirectoryName(dest));
                    Replace(Path.Combine(folder,item.Index+".new"),dest);
                }
                if(Snapshot(dest)!=item.After)throw new IOException("写入校验失败 "+dest);
            }
            if(host!=HostState(runner))throw new IOException("启动器文件发生变化。");
            if(journal.PackagedToFlat)RemovePackageFolders(packageFolders,true);
            Point(dir,"latest",id);Point(dir,"pending","");
        }catch(Exception error){
            try{Restore(runner,dir,id,true);}
            catch(Exception restore){throw new IOException(error.Message+" 恢复未完成，请保留备份并重试回滚。"+restore.Message,new AggregateException(error,restore));}
            throw new IOException("已自动恢复原文件。"+error.Message,error);
        }
    }
}
