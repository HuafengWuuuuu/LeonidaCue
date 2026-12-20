using System;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Collections.Generic;
using System.Net;
using System.Security.Cryptography;
using System.Diagnostics;

internal static partial class Setup {
    internal const string MiSansUrl="https://hyperos.mi.com/font-download/MiSans_Global_ALL.zip";
    // Official upstream files for the two open fonts.  They are fetched only
    // when the corresponding Mod-private file is missing.
    internal const string WenKaiUrl="https://github.com/lxgw/LxgwWenKaiGB-Lite/releases/download/v1.530/LXGWWenKaiGBLite-Regular.ttf";
    internal const string ChillUrl="https://raw.githubusercontent.com/Warren2060/ChillRoundGothic/v3.750/ttf/ChillRoundGothic_Regular.ttf";
    internal static void Change(Runner runner,bool rollback,Action<string> progress=null,string[] fonts=null){
        runner.Stopped();
        if(progress==null)progress=Console.WriteLine;
        string fontWork=null;
        try{
            if(!rollback){
                runner.CheckHost();CheckState(runner);
                var selected=new List<string>();
                if(fonts!=null)selected.AddRange(fonts);
                fontWork=Path.Combine(Path.GetTempPath(),"LeonidaCue-fonts-"+Guid.NewGuid().ToString("N"));
                selected.AddRange(DownloadMissingFonts(runner,fontWork,progress));
                fonts=selected.Count==0?null:selected.ToArray();
            }
            Commit(runner,rollback,false,progress,fonts);
        }finally{
            try{if(fontWork!=null&&Directory.Exists(fontWork))Directory.Delete(fontWork,true);}catch(IOException){}catch(UnauthorizedAccessException){}
        }
    }
    internal static void Uninstall(Runner runner,Action<string> progress=null){
        Commit(runner,false,true,progress??Console.WriteLine);
    }
    // Download only to a caller-owned staging directory. The files are copied
    // into the Mod directory later by the normal transaction and never into
    // the Windows font directory. The two Microsoft fonts have no current
    // standalone official binary download, so they are copied automatically
    // from the user's Windows installation when present.
    internal static string[] DownloadMissingFonts(Runner runner,string work,Action<string> progress=null){
        if(progress==null)progress=Console.WriteLine;
        // Integration tests run without network access. Production installers
        // leave this unset and retain the five-minute per-font timeout.
        if(String.Equals(Environment.GetEnvironmentVariable("LEONIDA_CUE_OFFLINE"),"1",StringComparison.Ordinal))
            return new string[0];
        var needed=new HashSet<int>();
        foreach(var index in FixedFonts)
            if(!ValidFace(runner.At(Files[index]),index))needed.Add(index);
        if(needed.Count==0)return new string[0];
        Directory.CreateDirectory(work);
        var result=new List<string>();
        var systemFonts=Environment.GetFolderPath(Environment.SpecialFolder.Fonts);
        if(needed.Contains(MiSansFontIndex)&&!CopyExistingFont(systemFonts,MiSansFontIndex,new[]{"MiSans.ttf","MiSans-Regular.ttf"},work,result))Try(progress,"MiSans",delegate{
            var outerPath=Path.Combine(work,"MiSans_Global_ALL.zip");
            progress("正在从 MiSans 官方页面下载字体…");DownloadFile(MiSansUrl,outerPath);
            var nestedPath=Path.Combine(work,"MiSans.zip");
            using(var outer=new ZipArchive(File.OpenRead(outerPath),ZipArchiveMode.Read)){
                var entry=outer.Entries.FirstOrDefault(e=>e.FullName.EndsWith("/MiSans.zip",StringComparison.OrdinalIgnoreCase)||e.FullName.Equals("MiSans.zip",StringComparison.OrdinalIgnoreCase));
                if(entry==null)throw new IOException("官方压缩包中没有找到简体中文字体。");
                using(var input=entry.Open())using(var output=new FileStream(nestedPath,FileMode.Create,FileAccess.Write,FileShare.None,65536))input.CopyTo(output);
            }
            using(var nested=new ZipArchive(File.OpenRead(nestedPath),ZipArchiveMode.Read)){
                var entry=nested.Entries.FirstOrDefault(e=>e.FullName.EndsWith("/ttf/MiSans-Regular.ttf",StringComparison.OrdinalIgnoreCase)||e.FullName.Equals("MiSans-Regular.ttf",StringComparison.OrdinalIgnoreCase));
                if(entry==null)throw new IOException("压缩包中没有找到 MiSans-Regular.ttf。");
                var path=Path.Combine(work,"MiSans.ttf");
                using(var input=entry.Open())using(var output=new FileStream(path,FileMode.Create,FileAccess.Write,FileShare.None,65536))input.CopyTo(output);
                result.Add(path);
            }
        });
        if(needed.Contains(11)&&!CopyExistingFont(systemFonts,11,new[]{"LXGWWenKaiGBLite-Regular.ttf","LXGWWenKaiGBLite-Medium.ttf","LXGWWenKaiGBLite-Light.ttf"},work,result)){
            var path=Path.Combine(work,"LXGWWenKaiGBLite-Regular.ttf");
            Try(progress,"霞鹜文楷 GB 轻便版",delegate{progress("正在从霞鹜文楷官方发布页下载字体…");DownloadFile(WenKaiUrl,path);result.Add(path);});
        }
        if(needed.Contains(13)&&!CopyExistingFont(systemFonts,13,new[]{"ChillRoundGothic-Regular.ttf","ChillRoundGothic_Normal.ttf","ChillRoundGothic_Medium.ttf"},work,result)){
            var path=Path.Combine(work,"ChillRoundGothic-Regular.ttf");
            Try(progress,"寒蝉圆黑体",delegate{progress("正在从寒蝉圆黑体官方发布页下载字体…");DownloadFile(ChillUrl,path);result.Add(path);});
        }
        if(needed.Contains(YaHeiFontIndex))Try(progress,"微软雅黑",delegate{CopySystemFont(systemFonts,"msyh.ttc",work,result,"微软雅黑");});
        if(needed.Contains(SimSunFontIndex))Try(progress,"宋体",delegate{CopySystemFont(systemFonts,"simsun.ttc",work,result,"宋体");});
        result.RemoveAll(path=>{
            int expected=Path.GetFileName(path).StartsWith("MiSans",StringComparison.OrdinalIgnoreCase)?MiSansFontIndex:
                Path.GetFileName(path).StartsWith("LXGW",StringComparison.OrdinalIgnoreCase)?11:
                Path.GetFileName(path).StartsWith("Chill",StringComparison.OrdinalIgnoreCase)?13:
                Path.GetFileName(path).StartsWith("msyh",StringComparison.OrdinalIgnoreCase)?YaHeiFontIndex:SimSunFontIndex;
            if(ValidFace(path,expected))return false;
            progress("字体文件不完整或字体名称不匹配，已跳过 "+Path.GetFileName(path));
            return true;
        });
        progress("本次已准备 "+result.Count+" 款固定字体。");
        return result.ToArray();
    }
    static void Try(Action<string> progress,string label,Action action){
        try{action();}
        catch(Exception e){progress(label+"下载失败或超时，已跳过。 "+e.GetBaseException().Message);}
    }
    static void CopySystemFont(string folder,string name,string work,List<string> result,string label){
        var source=Path.Combine(folder,name);
        if(!File.Exists(source))throw new IOException("未找到 Windows 字体 "+label+"（"+name+"），已跳过。");
        var target=Path.Combine(work,name);File.Copy(source,target,true);result.Add(target);
    }
    static bool CopyExistingFont(string folder,int expected,string[] names,string work,List<string> result){
        foreach(var name in names){
            var source=Path.Combine(folder,name);
            try{
                if(!ValidFace(source,expected))continue;
                var target=Path.Combine(work,name);File.Copy(source,target,true);result.Add(target);return true;
            }catch(IOException){}catch(UnauthorizedAccessException){}
        }
        return false;
    }
    static void DownloadFile(string url,string path){
        ServicePointManager.SecurityProtocol=SecurityProtocolType.Tls12;
        var req=(HttpWebRequest)WebRequest.Create(url);req.Timeout=30000;req.ReadWriteTimeout=30000;req.UserAgent="LeonidaCue-Installer";
        if(!String.Equals(((Uri)req.RequestUri).Scheme,"https",StringComparison.OrdinalIgnoreCase))throw new IOException("字体下载地址不是 HTTPS。");
        var clock=Stopwatch.StartNew();
        using(var response=req.GetResponse())using(var input=response.GetResponseStream())using(var output=new FileStream(path,FileMode.Create,FileAccess.Write,FileShare.None,65536)){
            var buffer=new byte[65536];int n;
            while((n=input.Read(buffer,0,buffer.Length))>0){
                output.Write(buffer,0,n);
                if(clock.Elapsed>TimeSpan.FromMinutes(5))throw new IOException("下载超过 5 分钟。");
            }
            output.Flush(true);
        }
        if(new FileInfo(path).Length<12)throw new IOException("字体下载文件为空或不完整。");
    }
}
