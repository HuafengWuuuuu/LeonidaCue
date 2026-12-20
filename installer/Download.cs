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
    // Keep metadata optional and local to the installation. The pinned
    // revision identifies the supported upstream song-title metadata.
    const string TitlesUrl="https://raw.githubusercontent.com/liusihang/GTAVI-LocalizationPlus-Translations/d671aac3bab43d956263611add5200e161d666d8/catalog/music/resource.json";
    const string TitlesHash="90fd77dfb034298e80750c9add182b80d29e3dab353168a18fb6d8214bae592b";
    internal static byte[] SongTitles(byte[] raw){
        if(Digest(raw)!="137f88507ba91d3563dea79c6917096987697e91ac80def18a6963cadeb8cbd4")
            throw new InvalidDataException("曲目表校验失败");
        var root=new System.Web.Script.Serialization.JavaScriptSerializer().Deserialize<Dictionary<string,object>>(Utf8.GetString(raw));
        var tracks=(Dictionary<string,object>)root["tracks"];
        var output=new System.Text.StringBuilder();
        foreach(var row in tracks.OrderBy(t=>t.Key,StringComparer.Ordinal)){
            if(!System.Text.RegularExpressions.Regex.IsMatch(row.Key,"^[0-9a-f]{8}$"))continue;
            var title=(string)((Dictionary<string,object>)row.Value)["title"];
            int artist=title.IndexOf(" — ",StringComparison.Ordinal);
            if(artist<=0)continue;
            output.Append(row.Key).Append('\t').Append(title.Substring(0,artist).Trim()).Append('\n');
        }
        var bytes=Utf8.GetBytes(output.ToString());
        if(Digest(bytes)!=TitlesHash)throw new InvalidDataException("歌名索引校验失败");
        return bytes;
    }
    static byte[] PrepareTitles(Runner runner,Action<string> progress){
        if(Snapshot(runner.At(Files[TitlesIndex]))==TitlesHash)return null;
        progress("正在获取上游曲目表…");
        try{
            ServicePointManager.SecurityProtocol=SecurityProtocolType.Tls12;
            var req=(HttpWebRequest)WebRequest.Create(TitlesUrl);
            req.Timeout=10000;req.ReadWriteTimeout=10000;req.UserAgent="LeonidaCue-Installer";
            using(var response=req.GetResponse())using(var input=response.GetResponseStream()){
                var data=new byte[113680];
                int at=0,n;
                while(at<data.Length&&(n=input.Read(data,at,data.Length-at))>0)at+=n;
                if(at!=data.Length||input.ReadByte()!=-1)throw new IOException("曲目表大小不符");
                return SongTitles(data);
            }
        }catch(Exception ex){
            progress("跳过歌名，歌词仍可用。"+ex.GetBaseException().Message);return null;
        }
    }
    internal static void Change(Runner runner,bool rollback,Action<string> progress=null,string[] fonts=null){
        runner.Stopped();
        if(progress==null)progress=Console.WriteLine;
        string fontWork=null;
        try{
            byte[] titles=null;
            if(!rollback){
                runner.CheckHost();CheckState(runner);
                titles=PrepareTitles(runner,progress);
                var selected=new List<string>();
                if(fonts!=null)selected.AddRange(fonts);
                fontWork=Path.Combine(Path.GetTempPath(),"LeonidaCue-fonts-"+Guid.NewGuid().ToString("N"));
                selected.AddRange(DownloadMissingFonts(runner,fontWork,progress));
                fonts=selected.Count==0?null:selected.ToArray();
            }
            Commit(runner,rollback,false,progress,fonts,titles);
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
