using System;
using System.IO;
using System.Text;
using System.Collections.Generic;
using System.Web.Script.Serialization;

internal sealed partial class Catalog {
    internal const string PackHash = "057d58271c8ad6238023e16859e32006e4b16476bc80e8ffaa6e5576deb315f6";
    internal const string Profile = "1.0.2.1-v1.2.0-3";
    static readonly UTF8Encoding Utf8 = new UTF8Encoding(false,true);
    static string root;
    internal const long AudioSize=28543454672L;
    internal const string GameHash="e95020b2fa4a721db3df59fdecf75621730ac559d8835252f6c3b658d5a08993";
    internal const string TitleName="game_scarlett_master.exe";

    static string ManualPath() {
        string file=Path.Combine(root,"LeonidaCue.ini");
        if(!File.Exists(file))return null;
        bool section=false;
        foreach(string line in File.ReadLines(file,Utf8)){
            string s=line.Trim();
            if(s.StartsWith("["))section=s.Equals("[LeonidaCue]",StringComparison.OrdinalIgnoreCase);
            int split=s.IndexOf('=');
            if(section && split>0 && s.Substring(0,split).Trim().Equals("GameDir",StringComparison.OrdinalIgnoreCase))
                return s.Substring(split+1).Trim();
        }
        return null;
    }

    static string VodkaPath(string folder) {
        string cfg=Path.Combine(folder,"launcher-config.json");
        if(!File.Exists(cfg))return null;
        try {
            var settings=new JavaScriptSerializer().Deserialize<Dictionary<string,object>>(File.ReadAllText(cfg,Utf8));
            object p,value;
            if(settings==null || !settings.TryGetValue("paths",out p))return null;
            var paths=p as Dictionary<string,object>;
            if(paths!=null && paths.TryGetValue("gameDir",out value))return value as string;
        } catch(ArgumentException){} catch(InvalidOperationException){}
        return null;
    }

    static string LocalPath(string raw) {
        if(String.IsNullOrWhiteSpace(raw))return null;
        string p=raw.Trim();
        if(p.Length>=2 && p[0]=='"' && p[p.Length-1]=='"')p=p.Substring(1,p.Length-2);
        if(p.Length<3 || !Char.IsLetter(p[0]) || p[1]!=':' || (p[2]!='\\' && p[2]!='/'))return null;
        try {return Path.GetFullPath(p);}
        catch(ArgumentException){} catch(NotSupportedException){} catch(PathTooLongException){}
        return null;
    }

    static bool HasFiles(string dir) {
        return dir!=null && File.Exists(Path.Combine(dir,TitleName)) && File.Exists(Path.Combine(dir,"audio.rpf"));
    }

    static IEnumerable<string> LauncherPaths(string app,string scope) {
        bool vodka=File.Exists(Path.Combine(app,"vodka.exe"));
        bool larp=File.Exists(Path.Combine(app,"larp.exe"));
        string json=Path.Combine(app,"launcher-config.json");
        var runner=new DirectoryInfo(app);
        bool bin=runner.Parent!=null&&runner.Name.Equals("bin",StringComparison.OrdinalIgnoreCase);
        // LMB keeps its config in the launcher root and may rename the runtime
        // executable, so I offer lmb.toml independently of larp.exe.
        if(bin){
            if(!vodka)yield return LmbTomlPath(runner.Parent.FullName);
            string file=Path.Combine(runner.Parent.FullName,"game-dir.txt");
            if(larp && File.Exists(file))using(var reader=new StreamReader(file,Utf8))yield return reader.ReadLine();
        }
        // Bundles may keep their game path next to the selected launcher
        // while loading VISE several directories below it. Prefer local data.
        var limit=new DirectoryInfo(scope??app);
        if(!vodka&&!larp&&bin&&runner.FullName.Equals(limit.FullName,StringComparison.OrdinalIgnoreCase))
            limit=runner.Parent;
        for(var dir=runner;dir!=null;dir=dir.Parent){
            if(!dir.FullName.Equals(limit.FullName,StringComparison.OrdinalIgnoreCase)&&
               !dir.FullName.StartsWith(limit.FullName.TrimEnd('\\')+"\\",StringComparison.OrdinalIgnoreCase))break;
            yield return VodkaPath(dir.FullName);
            yield return LmbTomlPath(dir.FullName);
            string file=Path.Combine(dir.FullName,"game-dir.txt");
            if(File.Exists(file))using(var reader=new StreamReader(file,Utf8))yield return reader.ReadLine();
            yield return dir.FullName;
            if(dir.FullName.Equals(limit.FullName,StringComparison.OrdinalIgnoreCase))break;
        }
        if(vodka){
            string roaming=Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData);
            if(!String.IsNullOrEmpty(roaming) && !File.Exists(json) && !File.Exists(Path.Combine(app,"vodka-portable.txt")))
                yield return VodkaPath(Path.Combine(roaming,"app.skuza.vodka"));
        }
        if(larp)yield return Environment.GetEnvironmentVariable("LARP_GAME_DIR");
    }

    // A user override or an explicit running title is authoritative. Never silently
    // substitute another installation if either one points to missing files.
    static int LocateGame(string title,out string game,string scope=null) {
        string manual=ManualPath();
        if(!String.IsNullOrWhiteSpace(manual)){
            game=LocalPath(manual);
            return HasFiles(game)?0:7;
        }
        game=null;
        if(!String.IsNullOrEmpty(title)){
            string path=LocalPath(title);
            if(path!=null && String.Equals(Path.GetFileName(path),TitleName,StringComparison.OrdinalIgnoreCase))
                game=Path.GetDirectoryName(path);
            if(game!=null)return HasFiles(game)?0:6;
        }
        string app=Path.GetFullPath(Path.Combine(root,@"..\.."));
        foreach(string raw in LauncherPaths(app,scope)){
            game=LocalPath(raw);
            if(HasFiles(game))return 0;
        }
        game=null;
        return 6;
    }
}
