using System;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Collections.Generic;
using System.Windows.Forms;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Web.Script.Serialization;

// Compile with the same path resolver and resource profile as the catalog helper.
internal sealed partial class Catalog {
    internal static void Generate(string pack,string game,string work,Action<string> progress){
        string file=Path.Combine(work,"catalog.bin");
        // Automatic downloads keep the validated temporary ZIP open with
        // DeleteOnClose until all staging and file checks have finished.
        using(var input=new FileStream(pack,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)){
            if(Digest(input)!=PackHash)throw new IOException("字幕包校验失败。");
            input.Position=0;
            using(var zip=new ZipArchive(input,ZipArchiveMode.Read))
                new Catalog().Build(zip,Path.Combine(game,"audio.rpf"),work,file,progress);
        }
        File.WriteAllText(Path.Combine(work,"catalog.version"),Profile+" "+PackHash+" "+Digest(file),Utf8);
    }
    internal static string Resolve(string runner) {
        root=Path.Combine(runner,"plugins","LeonidaCue");
        string game;
        int code=LocateGame(null,out game);
        if(code!=0)throw new IOException(code==7?"请检查 LeonidaCue.ini 中的 GameDir。":"未找到游戏，请先在启动器中配置游戏目录。");
        return game;
    }
}

internal sealed class Runner {
    internal readonly string Root, Kind;
    internal Runner(string path,string kind){Root=path; Kind=kind;}
    public override string ToString(){
        return Kind+(File.Exists(At(Setup.Files[3]))?"   ·   已安装     ":"   ·   未安装     ")+Root;
    }
    internal string At(string relative){return Path.Combine(Root,relative);}
    internal bool Installed {get{return File.Exists(At(Setup.Files[3]));}}
    internal bool Indexed(){
        string cache=At(Setup.Files[9]),stamp=At(Setup.Files[10]);
        return File.Exists(stamp)&&File.Exists(cache)&&new FileInfo(stamp).Length<512&&
            File.ReadAllText(stamp)==Catalog.Profile+" "+Catalog.PackHash+" "+Setup.Hash(cache);
    }
    internal static IEnumerable<Runner> Discover(string hint){
        var found=new Dictionary<string,Runner>(StringComparer.OrdinalIgnoreCase);
        Action<string> probe=delegate(string path){
            if(String.IsNullOrWhiteSpace(path))return;
            string dir=new DirectoryInfo(path).FullName;
            if(!Directory.Exists(dir) || (File.GetAttributes(dir)&FileAttributes.ReparsePoint)!=0)return;
            bool v=File.Exists(Path.Combine(dir,"vodka.exe")), l=File.Exists(Path.Combine(dir,"larp.exe"));
            if(v && l)throw new IOException("同一目录包含两个运行程序，请检查目录。 "+dir);
            if(v||l)found[dir]=new Runner(dir,v?"VODKA":"LARP");
        };
        Action<string> inspect=delegate(string path){
            if(String.IsNullOrWhiteSpace(path)||!Directory.Exists(path))return;
            if((File.GetAttributes(path)&FileAttributes.ReparsePoint)!=0)return;
            probe(path);probe(Path.Combine(path,"app"));probe(Path.Combine(path,"bin"));
        };
        if(!String.IsNullOrEmpty(hint)){
            inspect(File.Exists(hint)?Path.GetDirectoryName(Path.GetFullPath(hint)):hint);
            return found.Values;
        }
        foreach(var here in new[]{AppDomain.CurrentDomain.BaseDirectory,Environment.CurrentDirectory})inspect(here);
        var bases=new List<string>{
            Environment.GetEnvironmentVariable("LEONIDA_CUE_TARGET"),Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory),
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Programs")};
        foreach(var drive in DriveInfo.GetDrives().Where(d=>d.DriveType==DriveType.Fixed && d.IsReady)){
            string root=drive.RootDirectory.FullName;
            foreach(string name in new[]{"Game","Games","VODKA","Larp","LarpCity","游戏"})bases.Add(Path.Combine(root,name));
        }
        foreach(var path in bases.Distinct(StringComparer.OrdinalIgnoreCase)){
            if(String.IsNullOrWhiteSpace(path)||!Directory.Exists(path))continue;
            try{
                inspect(path);
                if((File.GetAttributes(path)&FileAttributes.ReparsePoint)!=0)continue;
                foreach(var sub in Directory.EnumerateDirectories(path)){
                    try{inspect(sub);}catch(UnauthorizedAccessException){}catch(IOException){}
                }
            }catch(UnauthorizedAccessException){}catch(IOException){}
        }
        return found.Values.OrderBy(r=>r.Root);
    }
    internal void Stopped(){
        foreach(string name in new[]{"vodka","larp","vodka-launcher","larp-launcher","LeonidaCatalog","game_scarlett_master"}){
            foreach(var proc in Process.GetProcessesByName(name))using(proc){
                string path;
                try{path=proc.MainModule.FileName;}catch(InvalidOperationException){continue;}
                if(path.StartsWith(Root.TrimEnd('\\')+"\\",StringComparison.OrdinalIgnoreCase) || name=="game_scarlett_master")
                    throw new IOException("请先退出游戏和所选启动器。 "+name);
            }
        }
    }
    internal string CheckHost(){
        Setup.Safe(Root);
        foreach(string rel in Setup.Files)Setup.Safe(At(rel));
        foreach(string rel in new[]{"vise_core.dll","plugins/vise-luau.asi","profiles/1.0.2.1.json","profiles/natives.1.0.2.1.json"}){
            string path=At(rel);
            if(!File.Exists(path)||new FileInfo(path).Length==0)throw new IOException("缺少 VISE 组件，请先安装或修复 VISE。 "+rel);
        }
        var profile=new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(File.ReadAllText(At("profiles/1.0.2.1.json")));
        if((string)profile["build"]!="1.0.2.1" || !String.Equals((string)profile["sha256"],Catalog.GameHash,StringComparison.OrdinalIgnoreCase))
            throw new IOException("VISE 游戏配置不匹配。");
        string game=Catalog.Resolve(Root);
        if(new FileInfo(Path.Combine(game,"audio.rpf")).Length!=Catalog.AudioSize ||
            Setup.Hash(Path.Combine(game,Catalog.TitleName))!=Catalog.GameHash)
            throw new IOException("游戏文件与 1.0.2.1 不匹配。");
        return game;
    }
    internal bool NeedsDownload(string pack){
        if(pack!=null){
            if(!File.Exists(pack)||Setup.Hash(pack)!=Catalog.PackHash)throw new IOException("所选 ZIP 校验失败，请选择原始 v1.2.0 简体中文包。");
            return false;
        }
        string zip=At(Setup.Files[Setup.PackIndex]);
        if(File.Exists(zip))return Setup.Hash(zip)!=Catalog.PackHash;
        return !Indexed();
    }
    internal string Check(string pack){
        string game=CheckHost();
        Setup.CheckState(this);
        game+=NeedsDownload(pack)?"  安装时将从 GitHub 下载中文字幕包（约 127 MiB）。":"  可使用本地字幕资源。";
        return game;
    }
}

internal static partial class Setup {
    [DllImport("kernel32.dll")] static extern IntPtr GetConsoleWindow();
    [DllImport("kernel32.dll")] static extern uint GetConsoleProcessList(uint[] ids,uint count);
    [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr hwnd,int cmd);
    [DllImport("user32.dll")] static extern bool SetProcessDPIAware();
    [STAThread]
    static int Main(string[] args){
        try{
            if(args.Length==0){
                if(GetConsoleProcessList(new uint[2],2)==1)ShowWindow(GetConsoleWindow(),0);
                SetProcessDPIAware();
                Application.EnableVisualStyles();
                Application.SetCompatibleTextRenderingDefault(false);
                Application.Run(new InstallerForm());
                return 0;
            }
            string target=null,pack=null,action=null;
            for(int i=0;i<args.Length;i++){
                string opt=args[i];
                if(opt=="--target" && i+1<args.Length)target=args[++i];
                else if(opt=="--pack" && i+1<args.Length)pack=Path.GetFullPath(args[++i]);
                else if(action==null && new[]{"--list","--verify","--install","--rollback","--uninstall"}.Contains(opt))action=opt;
                else if(opt=="--help"){
                    Console.WriteLine("LeonidaInstaller [--list | --verify | --install | --rollback | --uninstall] [--target folder] [--pack zip]");
                    return 0;
                }else throw new ArgumentException("参数错误 "+opt);
            }
            var choices=Runner.Discover(target).ToList();
            foreach(var item in choices)Console.WriteLine(item);
            if(action=="--list")return choices.Count==0?1:0;
            if(choices.Count!=1 || action==null)throw new IOException("请指定一个启动器目录及操作，详见 --help。");
            var selected=choices[0];
            if(action=="--rollback")Change(selected,null,true);
            else if(action=="--uninstall")Uninstall(selected);
            else if(action=="--install")Change(selected,pack,false);
            else{
                Console.WriteLine(selected.Check(pack));
                Console.WriteLine(selected.Indexed()?"Catalog ready":"Catalog will be generated during installation");

                foreach(var pair in Payload(selected,pack)){
                    string dest=selected.At(Files[pair.Key]);
                    Console.WriteLine((File.Exists(dest)?Hash(dest)==(pair.Key==PackIndex?Catalog.PackHash:Digest(pair.Value))?"Same ":"Update ":"New ")+Files[pair.Key]);
                }
            }
            Console.WriteLine("OK "+action);
            return 0;
        }catch(Exception e){
            if(args.Length==0)MessageBox.Show(e.Message,"Leonida Cue");
            else Console.Error.WriteLine(e.Message);
            return 1;
        }
    }
}
