using System;
using System.IO;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Reflection;
using System.Security.Cryptography;
using System.Web.Script.Serialization;

internal static partial class Setup {
    // Only these paths may be changed. Backup manifests never provide filesystem paths.
    internal static readonly string[] Files=new string[]{
        "plugins/LeonidaCue/LeonidaCatalog.exe","plugins/LeonidaCue/MinHook-LICENSE.txt",
        "scripts/diagnostic.luau","plugins/LeonidaAudioBridge.asi","plugins/LeonidaCue/LeonidaCue.ini",
        "plugins/LeonidaCue/LICENSE.txt","plugins/LeonidaCue/THIRD_PARTY_NOTICES.md",
        "plugins/LeonidaCue/pack.zh-Hans.zip","plugins/LeonidaCue/Display.ini",
        "plugins/LeonidaCue/catalog.bin","plugins/LeonidaCue/catalog.version",
        "plugins/LeonidaCue/fonts/LXGWWenKaiGBLite-Regular.ttf","plugins/LeonidaCue/fonts/LXGWWenKaiGBLite-OFL.txt",
        "plugins/LeonidaCue/fonts/ChillRoundGothic-Regular.ttf","plugins/LeonidaCue/fonts/ChillRoundGothic-OFL.txt"
    }.Concat(Enumerable.Range(1,8).Select(n=>"plugins/LeonidaCue/fonts/Custom"+n+".ttf"))
     .Concat(new[]{"plugins/LeonidaCue/fonts/MiSans.ttf",
                  "plugins/LeonidaCue/fonts/MicrosoftYaHeiUI.ttf",
                  "plugins/LeonidaCue/fonts/SimSun.ttf",
                  "plugins/LeonidaCue/song-titles.tsv",
                  "plugins/LeonidaCue/fonts/NotoSansSC-Regular.otf",
                  "plugins/LeonidaCue/fonts/NotoSansSC-OFL.txt"}).ToArray();
    const int TitlesIndex=26;
    const int UserFonts=15;
    static readonly int[] LegacyCleanup={0,7,11,12,13,14,23,24,25};
    // Keep the ASI first so uninstall disables it before removing its resources.
    static readonly int[] RemovalFiles=new[]{3,2,1,5,6,9,10,27,28,TitlesIndex}.Concat(LegacyCleanup).ToArray();
    static readonly int[] ResourceFiles={1,2,3,4,5,6,9,10,TitlesIndex,27,28};
    const string Store=".leonida-install";
    static readonly UTF8Encoding Utf8=new UTF8Encoding(false,true);
    internal static void Change(Runner runner,bool rollback,Action<string> progress=null,string[] fonts=null,string hotkey=null){
        runner.Stopped();
        if(progress==null)progress=Console.WriteLine;
        if(!rollback){
            progress(Runner.Requirement);
            string warning=runner.CheckHost();
            if(warning!="")progress(warning);
            CheckState(runner);
        }
        Commit(runner,rollback,false,progress,fonts,hotkey);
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
    static Dictionary<int,byte[]> Payload(Runner runner){
        var data=new Dictionary<int,byte[]>();
        for(int resource=0;resource<ResourceFiles.Length;resource++){
            int index=ResourceFiles[resource];
            // Existing settings, comments and encoding are left byte-for-byte intact.
            if(index==4&&File.Exists(runner.At(Files[index])))continue;
            using(var s=Assembly.GetExecutingAssembly().GetManifestResourceStream("file"+resource))
            using(var m=new MemoryStream()){
                if(s==null||s.Length==0)throw new IOException("安装文件不完整 "+Files[index]);
                s.CopyTo(m);
                data[index]=m.ToArray();
            }
        }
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
        using(var stream=new FileStream(tmp,FileMode.CreateNew,FileAccess.Write)){
            var bytes=Utf8.GetBytes(id);stream.Write(bytes,0,bytes.Length);stream.Flush(true);
        }
        Replace(tmp,Path.Combine(folder,name));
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
    static bool ValidEntry(Entry item,bool removal){
        if(item==null||item.Index<0||item.Index>=Files.Length||item.Before==item.After||
           !ValidDigest(item.Before)||!ValidDigest(item.After))return false;
        if(removal)return item.After==null&&RemovalFiles.Contains(item.Index);
        if(item.After==null)return LegacyCleanup.Contains(item.Index);
        // Earlier installers also wrote the legacy resources. Custom slots
        // are only populated when empty, and Display.ini is player-owned.
        if(item.Index>=UserFonts&&item.Index<UserFonts+UserFontCount)return item.Before==null;
        return ResourceFiles.Contains(item.Index)||LegacyCleanup.Contains(item.Index);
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
            journal.Items==null||journal.Items.Count==0||journal.Items.Count>Files.Length)
            throw new IOException("回滚记录与所选目录不符。");
        var seen=new HashSet<int>();
        foreach(var item in journal.Items){
            if(!ValidEntry(item,journal.Removal)||!seen.Add(item.Index))
                throw new IOException("回滚项目无效。");
            string current=Snapshot(runner.At(Files[item.Index]));
            if(current!=item.After && current!=item.Before)throw new IOException("文件已被外部修改，保留现状 "+Files[item.Index]);
            if(item.Before!=null && Snapshot(Path.Combine(folder,item.Index+".bak"))!=item.Before)
                throw new IOException("备份缺失或损坏 "+Files[item.Index]);
        }
        if(!interrupted)Point(dir,"pending",id);
        foreach(var item in journal.Items.AsEnumerable().Reverse()){
            string dest=runner.At(Files[item.Index]), current=Snapshot(dest);
            if(current==item.Before)continue;
            if(current!=item.After)throw new IOException("回滚期间文件发生变化 "+dest);
            if(item.Before==null)File.Delete(dest);
            else{
                string tmp=Path.Combine(folder,Guid.NewGuid().ToString("N")+".tmp");
                File.Copy(Path.Combine(folder,item.Index+".bak"),tmp);
                if(Hash(tmp)!=item.Before)throw new IOException("备份校验失败。");
                if(Snapshot(dest)!=item.After)throw new IOException("回滚期间文件发生变化 "+dest);
                Replace(tmp,dest);
            }
            if(Snapshot(dest)!=item.Before)throw new IOException("恢复校验失败 "+dest);
        }
        Point(dir,"latest",journal.Parent);
        Point(dir,"pending","");
    }
    static string HostState(Runner runner){
        var files=new[]{"launcher-config.json","vise.ini","vise_core.dll",
            "xinput1_4.dll","plugins/vise-luau.asi","bindings.ini","../game-dir.txt","../options.ini"};
        // Include the launcher's own entry files in the read-only integrity check.
        var entries=Directory.EnumerateFiles(runner.Root,"launch.*").OrderBy(p=>p,StringComparer.OrdinalIgnoreCase);
        return String.Join("|",files.Select(n=>File.Exists(runner.At(n))?Hash(runner.At(n)):"-")
            .Concat(entries.Select(path=>Path.GetFileName(path)+"="+Hash(path))));
    }
    static void Commit(Runner runner,bool rollback,bool remove,Action<string> progress,string[] fonts=null,string hotkey=null){
        runner.Stopped();
        string dir=runner.At(Store);
        Safe(dir);
        foreach(string file in Files)Safe(runner.At(file));
        if(remove&&!runner.Installed&&!File.Exists(runner.At(Files[0])))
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
            string id=Guid.NewGuid().ToString("N"),work=Path.Combine(dir,"work-"+id);
            var journal=new Journal{Target=runner.Root,Parent=previous,Removal=remove,Items=new List<Entry>()};
            string iniBefore=remove?null:Snapshot(runner.At(Files[4]));
            var data=remove?new Dictionary<int,byte[]>():Payload(runner);
            if(!remove&&hotkey!=null){
                byte[] ini=iniBefore==null?data[4]:File.ReadAllBytes(runner.At(Files[4]));
                if(iniBefore!=null&&Digest(ini)!=iniBefore)throw new IOException("配置已变化，请重新检查。");
                data[4]=PanelHotkey.Update(ini,hotkey);
            }
            if(!remove&&fonts!=null)ImportFonts(runner,data,fonts);
            try{
                string script=runner.At(Files[2]);
                if(File.Exists(script)&&!File.ReadAllText(script).Contains("leonida.bridge.status"))
                    throw new IOException("diagnostic.luau 属于其他程序，已保留原文件。请先确认文件归属。");
                if(remove){
                    // Disable the ASI first. Keep both user INIs and unrelated files.
                    foreach(int i in RemovalFiles){
                        string old=Snapshot(runner.At(Files[i]));
                        if(old!=null)journal.Items.Add(new Entry{Index=i,Before=old});
                    }
                }else{
                    if(data.ContainsKey(9)&&data.ContainsKey(10))progress("正在校验预构建字幕映射表…");
                    else if(!runner.Indexed())throw new IOException("安装包缺少预构建映射表。");
                    else progress("已校验现有字幕映射表，直接复用。");
                    foreach(var pair in data.OrderBy(p=>p.Key==3?Files.Length:p.Key)){
                        int i=pair.Key;
                        string old=Snapshot(runner.At(Files[i]));
                        if(i==4&&old!=iniBefore)throw new IOException("配置已变化，请重新检查。");
                        string next=Digest(pair.Value);
                        if(old!=next)journal.Items.Add(new Entry{Index=i,Before=old,After=next});
                    }
                    // The catalog helper, subtitle pack and fixed fonts are
                    // retired. Record their backups with the rest of the upgrade.
                    foreach(int i in LegacyCleanup){
                        string old=Snapshot(runner.At(Files[i]));
                        if(old!=null)journal.Items.Add(new Entry{Index=i,Before=old,After=null});
                    }
                }
                if(journal.Items.Count==0)return;
                progress(remove?"正在备份并卸载插件…":"正在安装并校验文件…");
                try{Apply(runner,dir,id,work,data,journal);}
                catch{
                    // Only discard staging for a transaction that was never
                    // committed or has already been completely recovered.
                    string failed=Path.Combine(dir,id);
                    if(Directory.Exists(failed)&&ReadId(dir,"pending")!=id&&ReadId(dir,"latest")!=id){
                        foreach(var item in journal.Items){
                            File.Delete(Path.Combine(failed,item.Index+".new"));
                            File.Delete(Path.Combine(failed,item.Index+".bak"));
                        }
                        File.Delete(Path.Combine(failed,"manifest.json"));
                        Directory.Delete(failed);
                    }
                    throw;
                }
            }finally{
                if(Directory.Exists(work)){
                    foreach(string file in new[]{"catalog.bin","catalog.version","part.sqlite","cues","text"})
                        File.Delete(Path.Combine(work,file));
                    Directory.Delete(work);
                }
            }
        }
    }
    static void Apply(Runner runner,string dir,string id,string work,Dictionary<int,byte[]> data,Journal journal){
        string host=HostState(runner),folder=Path.Combine(dir,id);
        Directory.CreateDirectory(folder);
        // Stage and validate every replacement and backup before touching the first live file.
        foreach(var item in journal.Items){
            string dest=runner.At(Files[item.Index]), stem=Path.Combine(folder,item.Index.ToString());
            Directory.CreateDirectory(Path.GetDirectoryName(dest));
            if(item.Before!=null){
                File.Copy(dest,stem+".bak");
                if(Hash(stem+".bak")!=item.Before)throw new IOException("备份校验失败 "+dest);
            }
            if(journal.Removal||item.After==null)continue;
            File.WriteAllBytes(stem+".new",data[item.Index]);
            if(Hash(stem+".new")!=item.After)throw new IOException("暂存校验失败 "+dest);
        }
        File.WriteAllText(Path.Combine(folder,"manifest.json"),new JavaScriptSerializer().Serialize(journal),Utf8);
        runner.Stopped();
        Point(dir,"pending",id);
        try{
            foreach(var item in journal.Items){
                string dest=runner.At(Files[item.Index]);
                if(Snapshot(dest)!=item.Before)throw new IOException("安装期间文件发生变化 "+dest);
                if(journal.Removal||item.After==null)File.Delete(dest);
                else Replace(Path.Combine(folder,item.Index+".new"),dest);
                if(Snapshot(dest)!=item.After)throw new IOException("写入校验失败 "+dest);
            }
            if(host!=HostState(runner))throw new IOException("启动器文件发生变化。");
            Point(dir,"latest",id);Point(dir,"pending","");
        }catch(Exception error){
            try{Restore(runner,dir,id,true);}
            catch(Exception restore){throw new IOException(error.Message+" 恢复未完成，请保留备份并重试回滚。"+restore.Message);}
            throw new IOException("已自动恢复原文件。"+error.Message);
        }
    }
}
