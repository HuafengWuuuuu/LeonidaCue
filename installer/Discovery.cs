using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;

internal sealed partial class Runner {
    static readonly string[] Required={
        "vise_core.dll","plugins/vise-luau.asi","profiles/1.0.2.1.json","profiles/natives.1.0.2.1.json"
    };
    static readonly HashSet<string> Skip=new HashSet<string>(StringComparer.OrdinalIgnoreCase){
        ".leonida-install",".git","leonida-diagnostics","leonida-recordings","shader-cache",
        "cache","backups","backup","ViceSubNative-backups"
    };

    static bool UsableDirectory(string path){
        return Directory.Exists(path)&&(File.GetAttributes(path)&FileAttributes.ReparsePoint)==0;
    }
    static Runner Probe(string dir,string scope,string exe,bool exact){
        bool core=File.Exists(Path.Combine(dir,Required[0]));
        bool vodka=File.Exists(Path.Combine(dir,"vodka.exe")),larp=File.Exists(Path.Combine(dir,"larp.exe"));
        if(vodka&&larp){
            if(exact)throw new IOException("同一目录包含两个运行程序，请检查目录。 "+dir);
            return null;
        }
        // Keep known installations accessible for repair or rollback even if
        // VISE has been removed. CheckHost still rejects incomplete installs.
        if(!core&&!vodka&&!larp&&!Directory.Exists(Path.Combine(dir,".leonida-install"))&&
           !(exact&&File.Exists(Path.Combine(dir,Setup.Files[3]))))return null;
        string parent=Path.GetDirectoryName(dir);
        string kind=vodka?"VODKA":(File.Exists(Path.Combine(parent??dir,"lmb.toml"))?"LMB":larp?"LARP":"VISE");
        return new Runner(dir,kind,scope,exe);
    }
    // Validate the architecture without loading any code from the selected directory.
    static bool IsModule(string path){
        using(var reader=new BinaryReader(File.OpenRead(path))){
            var stream=reader.BaseStream;
            if(stream.Length<64||reader.ReadUInt16()!=0x5a4d)return false;
            stream.Position=60;
            long offset=reader.ReadUInt32();
            if(offset<64||offset>stream.Length-26)return false;
            stream.Position=offset;
            if(reader.ReadUInt32()!=0x4550||reader.ReadUInt16()!=0x8664)return false;
            stream.Position=offset+22;
            return (reader.ReadUInt16()&0x2000)!=0&&reader.ReadUInt16()==0x20b;
        }
    }
    bool Complete(){
        try{
            return Required.All(rel=>File.Exists(At(rel))&&new FileInfo(At(rel)).Length>0)&&
                   IsModule(At(Required[0]))&&IsModule(At(Required[1]));
        }catch(IOException){return false;}catch(UnauthorizedAccessException){return false;}
    }

    // A manual selection is the search boundary. Never walk up into sibling
    // installations, cross junctions or choose the first hit after truncation.
    static IEnumerable<Runner> Selected(string hint){
        string path=Path.GetFullPath(hint);
        bool file=File.Exists(path);
        bool dll=file&&String.Equals(Path.GetFileName(path),Required[0],StringComparison.OrdinalIgnoreCase);
        if(file&&!dll&&!String.Equals(Path.GetExtension(path),".exe",StringComparison.OrdinalIgnoreCase))
            throw new IOException("请选择启动程序、目录或 vise_core.dll。");
        var root=new DirectoryInfo(file?Path.GetDirectoryName(path):path);
        if(!root.Exists)return new Runner[0];
        Setup.Safe(path);
        string exe=file&&!dll?path:null;
        var found=new List<Runner>();
        var pending=new Queue<Tuple<DirectoryInfo,int>>();
        pending.Enqueue(Tuple.Create(root,0));
        int budget=2048;
        while(pending.Count>0){
            var item=pending.Dequeue();
            var folder=item.Item1;
            int depth=item.Item2;
            try{
                if(!UsableDirectory(folder.FullName))continue;
                var candidate=Probe(folder.FullName,root.FullName,exe,depth==0);
                if(candidate!=null)found.Add(candidate);
                if(dll||depth>=5||root.Parent==null)continue;
                foreach(var child in folder.EnumerateDirectories()){
                    if(Skip.Contains(child.Name))continue;
                    if(--budget==0)throw new InvalidOperationException("目录范围过大，请选择更具体的目录或 vise_core.dll。");
                    pending.Enqueue(Tuple.Create(child,depth+1));
                }
            }catch(UnauthorizedAccessException){if(depth==0)throw;}
             catch(IOException){if(depth==0)throw;}
        }
        var ready=found.Where(r=>r.Complete()).ToList();
        return (ready.Count!=0?ready:found).OrderBy(r=>r.Root,StringComparer.OrdinalIgnoreCase);
    }

    internal static IEnumerable<Runner> Discover(string hint){
        if(!String.IsNullOrEmpty(hint))return Selected(hint);
        // Startup discovery is deliberately shallow. Deep scans are opt-in.
        var found=new Dictionary<string,Runner>(StringComparer.OrdinalIgnoreCase);
        Action<string> inspect=delegate(string path){
            try{
                if(String.IsNullOrWhiteSpace(path)||!UsableDirectory(path))return;
                foreach(string dir in new[]{path,Path.Combine(path,"app"),Path.Combine(path,"bin")}){
                    if(!UsableDirectory(dir))continue;
                    string full=new DirectoryInfo(dir).FullName;
                    var candidate=Probe(full,Path.GetFullPath(path),null,false);
                    if(candidate!=null)found[full]=candidate;
                }
            }catch(UnauthorizedAccessException){}catch(IOException){}
        };
        foreach(var here in new[]{AppDomain.CurrentDomain.BaseDirectory,Environment.CurrentDirectory})inspect(here);
        var bases=new List<string>{
            Environment.GetEnvironmentVariable("LEONIDA_CUE_TARGET"),Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory),
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Programs")};
        foreach(var drive in DriveInfo.GetDrives().Where(d=>d.DriveType==DriveType.Fixed&&d.IsReady)){
            foreach(string name in new[]{"Game","Games","VODKA","Larp","LarpCity","游戏"})
                bases.Add(Path.Combine(drive.RootDirectory.FullName,name));
        }
        foreach(var path in bases.Distinct(StringComparer.OrdinalIgnoreCase)){
            try{
                if(String.IsNullOrWhiteSpace(path)||!UsableDirectory(path))continue;
                inspect(path);
                foreach(var sub in Directory.EnumerateDirectories(path))
                    if(!Skip.Contains(Path.GetFileName(sub)))inspect(sub);
            }catch(UnauthorizedAccessException){}catch(IOException){}
        }
        return found.Values.OrderBy(r=>r.Root,StringComparer.OrdinalIgnoreCase);
    }
}
