using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Windows.Forms;
using System.Diagnostics;
using System.ComponentModel;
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
        int self;
        using(var current=Process.GetCurrentProcess())self=current.Id;
        foreach(string name in names){
            var processes=Process.GetProcessesByName(name);
            try{
                foreach(var proc in processes){
                    if(proc.Id==self)continue;
                    string path=null;
                    try{
                        if(proc.HasExited)continue;
                        var module=proc.MainModule;
                        path=module==null?null:module.FileName;
                    }catch(InvalidOperationException){continue;}
                     catch(Win32Exception){}
                     catch(UnauthorizedAccessException){}
                    // The title itself blocks even when Windows hides its path.
                    // Same-name launcher processes require a matching executable path.
                    if(String.Equals(name,"game_scarlett_master",StringComparison.OrdinalIgnoreCase)||
                       (path!=null&&(String.Equals(path,SelectedExe,StringComparison.OrdinalIgnoreCase)||
                        path.StartsWith(Root.TrimEnd('\\')+"\\",StringComparison.OrdinalIgnoreCase))))
                        throw new IOException("请先退出游戏和所选启动器。 "+name);
                }
            }finally{
                foreach(var proc in processes)proc.Dispose();
            }
        }
    }
    internal const string Requirement="需要 VISE 0.7.1 及以上版本";
    const int ComponentJsonLimit=8*1024*1024;
    bool ComponentReady(string relative){
        var path=At(relative);
        Setup.Safe(path);
        try{
            if(!File.Exists(path))return false;
            if(relative==Luau)return IsModule(path);
            // Cap the input in bytes and support the full character count
            // of a valid file within that cap, including ASCII JSON.
            Dictionary<string,object> data;
            using(var stream=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read)){
                if(stream.Length>ComponentJsonLimit)return false;
                using(var reader=new StreamReader(stream,new System.Text.UTF8Encoding(false,true),true)){
                    var json=new JavaScriptSerializer{MaxJsonLength=ComponentJsonLimit};
                    data=json.Deserialize<Dictionary<string,object>>(reader.ReadToEnd());
                }
            }
            object build,value;
            if(data==null||!data.TryGetValue("build",out build)||(build as string)!="1.0.2.1")return false;
            if(relative==Profile)
                return data.TryGetValue("sha256",out value)&&String.Equals(value as string,Catalog.GameHash,StringComparison.OrdinalIgnoreCase);
            return data.TryGetValue("natives",out value)&&value is System.Collections.IList&&((System.Collections.IList)value).Count>0;
        }catch(IOException){return false;}
         catch(UnauthorizedAccessException){return false;}
         catch(ArgumentException){return false;}
         catch(InvalidOperationException){return false;}
         catch(FormatException){return false;}
         catch(OverflowException){return false;}
    }
    internal string CheckHost(){
        Setup.Safe(Root);
        foreach(string rel in Setup.Files)Setup.Safe(At(rel));
        Setup.Safe(At(Core));
        if(!File.Exists(At(Core))||!IsModule(At(Core)))
            throw new IOException("请选择含有效 Windows x64 vise_core.dll 的 VISE 目录。");
        // A launcher may supply these at startup. Never install or replace them here.
        var missing=new[]{Luau,Profile,Natives}.Where(rel=>!ComponentReady(rel)).ToArray();
        return missing.Length==0?"":"请核对 VISE 组件，缺失或不匹配可能影响运行。"+String.Join("、",missing);
    }
    internal bool NeedsCatalog(){
        return !Indexed();
    }
    internal string Check(){
        string warning=CheckHost();
        Setup.CheckState(this);
        return Requirement+Environment.NewLine+(warning==""?"":warning+Environment.NewLine)+
               Root+(Indexed()?"  ·  已有可用映射表。":"  ·  安装包将写入预构建映射表。");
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
