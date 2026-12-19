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
    internal const int PackIndex=7;
    internal static readonly string[] Files={
        "plugins/LeonidaCue/LeonidaCatalog.exe","plugins/LeonidaCue/MinHook-LICENSE.txt",
        "scripts/diagnostic.luau","plugins/LeonidaAudioBridge.asi","plugins/LeonidaCue/LeonidaCue.ini",
        "plugins/LeonidaCue/LICENSE.txt","plugins/LeonidaCue/THIRD_PARTY_NOTICES.md",
        "plugins/LeonidaCue/pack.zh-Hans.zip","plugins/LeonidaCue/Display.ini"
    };
    const string Store=".leonida-install";
    static readonly UTF8Encoding Utf8=new UTF8Encoding(false,true);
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
    static Dictionary<int,byte[]> Payload(Runner runner,string pack){
        var data=new Dictionary<int,byte[]>();
        for(int i=0;i<=6;i++){
            // Existing settings, comments and encoding are left byte-for-byte intact.
            if(i==4 && File.Exists(runner.At(Files[i])))continue;
            using(var s=Assembly.GetExecutingAssembly().GetManifestResourceStream("file"+i))
            using(var m=new MemoryStream()){
                if(s==null||s.Length==0)throw new IOException("安装文件不完整 "+Files[i]);
                s.CopyTo(m);data[i]=m.ToArray();
            }
        }
        if(pack!=null && Snapshot(runner.At(Files[PackIndex]))!=Catalog.PackHash)data[PackIndex]=null;

        return data;
    }
    public class Entry {
        public int Index {get;set;}
        public string Before {get;set;}
        public string After {get;set;}
    }
    public class Journal {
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
    static void Restore(Runner runner,string dir,string id,bool interrupted){
        string folder=Path.Combine(dir,id), manifest=Path.Combine(folder,"manifest.json");
        Safe(manifest);
        var journal=new JavaScriptSerializer().Deserialize<Journal>(File.ReadAllText(manifest));
        Guid parent;
        if(!String.Equals(journal.Target,runner.Root,StringComparison.OrdinalIgnoreCase)||
            (journal.Parent!=""&&!Guid.TryParseExact(journal.Parent,"N",out parent))||
            journal.Items==null||journal.Items.Count==0||journal.Items.Select(e=>e.Index).Distinct().Count()!=journal.Items.Count)
            throw new IOException("回滚记录与所选目录不符。");
        foreach(var item in journal.Items){
            if(item.Index<0||item.Index>=Files.Length||String.IsNullOrEmpty(item.After))throw new IOException("回滚项目无效。");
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
                Replace(tmp,dest);
            }
            if(Snapshot(dest)!=item.Before)throw new IOException("恢复校验失败 "+dest);
        }
        Point(dir,"latest",journal.Parent);
        Point(dir,"pending","");
    }
    static string HostState(Runner runner){
        var files=new[]{"vodka.exe","larp.exe","vodka-launcher.exe","launcher-config.json","vise.ini","vise_core.dll",
            "xinput1_4.dll","plugins/vise-luau.asi","bindings.ini","../game-dir.txt","../options.ini"};
        // Include the launcher's own entry files in the read-only integrity check.
        var entries=Directory.EnumerateFiles(runner.Root,"launch.*").OrderBy(p=>p,StringComparer.OrdinalIgnoreCase);
        return String.Join("|",files.Select(n=>File.Exists(runner.At(n))?Hash(runner.At(n)):"-")
            .Concat(entries.Select(path=>Path.GetFileName(path)+"="+Hash(path))));
    }
    static void Commit(Runner runner,string pack,bool rollback){
        runner.Stopped();
        string dir=runner.At(Store);
        Safe(dir);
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
            string host=HostState(runner),id=Guid.NewGuid().ToString("N"),folder=Path.Combine(dir,id);
            var data=Payload(runner,pack);
            var journal=new Journal{Target=runner.Root,Parent=previous,Items=new List<Entry>()};
            foreach(var pair in data.OrderBy(p=>p.Key==3?10:p.Key)){
                string old=Snapshot(runner.At(Files[pair.Key])),next=pair.Key==PackIndex?Catalog.PackHash:Digest(pair.Value);
                if(old!=next)journal.Items.Add(new Entry{Index=pair.Key,Before=old,After=next});
            }
            if(journal.Items.Count==0)return;
            Directory.CreateDirectory(folder);
            // Stage and validate every replacement and backup before touching the first live file.
            foreach(var item in journal.Items){
                string dest=runner.At(Files[item.Index]), stem=Path.Combine(folder,item.Index.ToString());
                Directory.CreateDirectory(Path.GetDirectoryName(dest));
                if(item.Before!=null){
                    File.Copy(dest,stem+".bak");
                    if(Hash(stem+".bak")!=item.Before)throw new IOException("备份校验失败 "+dest);
                }
                if(item.Index==PackIndex){
                    using(var src=new FileStream(pack,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete))
                    using(var dst=new FileStream(stem+".new",FileMode.CreateNew,FileAccess.Write))src.CopyTo(dst);
                }else File.WriteAllBytes(stem+".new",data[item.Index]);
                if(Hash(stem+".new")!=item.After)throw new IOException("暂存校验失败 "+dest);
            }
            File.WriteAllText(Path.Combine(folder,"manifest.json"),new JavaScriptSerializer().Serialize(journal),Utf8);
            runner.Stopped();
            Point(dir,"pending",id);
            try{
                foreach(var item in journal.Items){
                    string dest=runner.At(Files[item.Index]);
                    if(Snapshot(dest)!=item.Before)throw new IOException("安装期间文件发生变化 "+dest);
                    Replace(Path.Combine(folder,item.Index+".new"),dest);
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
}
