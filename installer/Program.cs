using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Windows.Forms;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Web.Script.Serialization;

internal sealed partial class Catalog {
}

internal sealed partial class Runner {
    internal readonly string Root, Kind, Scope, SelectedExe;
    internal Runner(string path,string kind,string scope,string exe){
        Root=path;Kind=kind;Scope=scope;SelectedExe=exe;
    }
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
    internal void Stopped(){
        var names=new HashSet<string>(StringComparer.OrdinalIgnoreCase){"LeonidaCatalog","game_scarlett_master"};
        if(SelectedExe!=null)names.Add(Path.GetFileNameWithoutExtension(SelectedExe));
        foreach(string exe in Directory.EnumerateFiles(Root,"*.exe"))names.Add(Path.GetFileNameWithoutExtension(exe));
        int self=Process.GetCurrentProcess().Id;
        foreach(string name in names){
            foreach(var proc in Process.GetProcessesByName(name))using(proc){
                if(proc.Id==self)continue;
                string path;
                try{path=proc.MainModule.FileName;}catch(InvalidOperationException){continue;}
                if(String.Equals(path,SelectedExe,StringComparison.OrdinalIgnoreCase)||path.StartsWith(Root.TrimEnd('\\')+"\\",StringComparison.OrdinalIgnoreCase) || name=="game_scarlett_master")
                    throw new IOException("请先退出游戏和所选启动器。 "+name);
            }
        }
    }
    internal void CheckHost(){
        Setup.Safe(Root);
        foreach(string rel in Setup.Files)Setup.Safe(At(rel));
        foreach(string rel in Required){
            string path=At(rel);Setup.Safe(path);
            if(!File.Exists(path)||new FileInfo(path).Length==0)throw new IOException("缺少 VISE 组件，请先安装或修复 VISE。 "+rel);
        }
        if(!IsModule(At(Required[0]))||!IsModule(At(Required[1])))
            throw new IOException("VISE 核心或 Luau 插件不是有效的 Windows x64 模块，请检查安装目录。");
        var json=new JavaScriptSerializer();
        var profile=json.Deserialize<Dictionary<string,object>>(File.ReadAllText(At(Required[2])));
        var native=json.Deserialize<Dictionary<string,object>>(File.ReadAllText(At(Required[3])));
        object build,hash,entries;
        if(profile==null||!profile.TryGetValue("build",out build)||(build as string)!="1.0.2.1"||
           !profile.TryGetValue("sha256",out hash)||!String.Equals(hash as string,Catalog.GameHash,StringComparison.OrdinalIgnoreCase))
            throw new IOException("VISE 游戏配置不匹配。");
        if(native==null||!native.TryGetValue("build",out build)||(build as string)!="1.0.2.1"||
           !native.TryGetValue("natives",out entries)||!(entries is System.Collections.IList)||((System.Collections.IList)entries).Count==0)
            throw new IOException("VISE 原生接口表与游戏版本不匹配。");
    }
    internal bool NeedsCatalog(){
        return !Indexed();
    }
    internal string Check(){
        CheckHost();
        Setup.CheckState(this);
        return Indexed()?Root+"  ·  已有可用映射表。":Root+"  ·  安装包将写入预构建映射表。";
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
            string target=null,action=null,hotkey=null;
            var fonts=new List<string>();
            for(int i=0;i<args.Length;i++){
                string opt=args[i];
                if(opt=="--target" && i+1<args.Length)target=args[++i];
                else if(opt=="--hotkey"&&i+1<args.Length&&hotkey==null){
                    hotkey=PanelHotkey.Parse(args[++i]);
                    if(hotkey==null)throw new ArgumentException("不支持的面板快捷键。");
                }
                else if(opt=="--font" && i+1<args.Length)fonts.Add(Path.GetFullPath(args[++i]));
                else if(action==null && new[]{"--list","--verify","--install","--rollback","--uninstall"}.Contains(opt))action=opt;
                else if(opt=="--help"){
                    Console.WriteLine("LeonidaInstaller [--list | --verify | --install | --rollback | --uninstall] [--target folder|vise_core.dll] [--font file.ttf ...] [--hotkey Ctrl+F11]");
                    return 0;
                }else throw new ArgumentException("参数错误 "+opt);
            }
            if(fonts.Count>8||(fonts.Count!=0&&action!="--install"&&action!="--verify"))
                throw new ArgumentException("只可在安装或校验时指定最多 8 款自定义字体。");
            if(hotkey!=null&&action!="--install")throw new ArgumentException("仅安装或更新时可指定快捷键。");
            var choices=Runner.Discover(target).ToList();
            foreach(var item in choices)Console.WriteLine(item);
            if(action=="--list")return choices.Count==0?1:0;
            if(choices.Count==0)throw new IOException("未找到 VISE，请选择包含 vise_core.dll 的目录。");
            if(choices.Count!=1 || action==null)throw new IOException("请指定唯一的 VISE 目录及操作，详见 --help。");
            var selected=choices[0];
            if(action=="--rollback")Change(selected,true);
            else if(action=="--uninstall")Uninstall(selected);
            else if(action=="--install")Change(selected,false,null,fonts.ToArray(),hotkey);
            else{
                Console.WriteLine(selected.Check());
                Console.WriteLine("PanelHotkey="+(PanelHotkey.Read(selected)??"invalid (using Equals)"));
                Console.WriteLine(selected.Indexed()?"Catalog ready":"Catalog will be installed from the release package");

                var payload=Payload(selected);
                ImportFonts(selected,payload,fonts.ToArray());
                foreach(var pair in payload){
                    string dest=selected.At(Files[pair.Key]);
                    Console.WriteLine((File.Exists(dest)?Hash(dest)==Digest(pair.Value)?"Same ":"Update ":"New ")+Files[pair.Key]);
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
