using System;
using System.IO;
using System.Linq;
using System.Net;
using System.Reflection;
using System.Diagnostics;
using System.Threading;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;

internal sealed class InstallerUpdate {
    const string Repo="HuafengWuuuuu/LeonidaCue";
    const string AssetName="LeonidaInstaller.exe";
    internal Version Version;
    internal string Notes;
    long size;
    string digest;
    public sealed class Asset {
        public string name {get;set;}
        public long size {get;set;}
        public string digest {get;set;}
    }
    public sealed class Release {
        public string tag_name {get;set;}
        public string body {get;set;}
        public bool? draft {get;set;}
        public bool? prerelease {get;set;}
        public Asset[] assets {get;set;}
    }
    internal static Version Current(){
        // Match the script embedded by this installer, independent of the selected game.
        using(var reader=new StreamReader(Assembly.GetExecutingAssembly().GetManifestResourceStream("file1"))){
            var match=Regex.Match(reader.ReadToEnd(),@"e\.version\s*==\s*""(\d+\.\d+\.\d+)""");
            if(!match.Success)throw new InvalidDataException("无法识别当前安装器的版本。");
            return new Version(match.Groups[1].Value);
        }
    }
    internal static InstallerUpdate Parse(string json,Version current){
        var r=new JavaScriptSerializer().Deserialize<Release>(json);
        Version v;
        if(r==null||r.draft!=false||r.prerelease!=false||
           !Regex.IsMatch(r.tag_name??"",@"\Av[0-9]+\.[0-9]+\.[0-9]+\z")||
           !System.Version.TryParse(r.tag_name.Substring(1),out v)||"v"+v!=r.tag_name)
            throw new InvalidDataException("未找到可用的正式版。");
        if(v<=current)return null;
        var files=(r.assets??new Asset[0]).Where(x=>x!=null&&x.name==AssetName).ToArray();
        if(files.Length!=1||files[0].size<=0||files[0].size>1024L*1024*1024||
           !Regex.IsMatch(files[0].digest??"",@"\Asha256:[a-fA-F0-9]{64}\z"))
            throw new InvalidDataException("发布包缺少安装器或有效的 SHA-256 校验值。");
        return new InstallerUpdate{Version=v,Notes=r.body??"",size=files[0].size,digest=files[0].digest.Substring(7)};
    }
    internal static bool Allowed(Uri url){
        return url.IsAbsoluteUri&&url.Scheme=="https"&&url.IsDefaultPort&&url.UserInfo==""&&
            (url.Host=="api.github.com"||url.Host=="github.com"||
             url.Host=="release-assets.githubusercontent.com"||url.Host=="objects.githubusercontent.com");
    }
    static HttpWebResponse Get(string address){
        var url=new Uri(address);
        ServicePointManager.SecurityProtocol|=SecurityProtocolType.Tls12;
        for(int hop=0;hop<5&&Allowed(url);hop++){
            var request=(HttpWebRequest)WebRequest.Create(url);
            request.UserAgent="LeonidaCue-Installer";
            request.AllowAutoRedirect=false;
            request.Timeout=15000;request.ReadWriteTimeout=30000;
            var response=(HttpWebResponse)request.GetResponse();
            if(response.StatusCode==HttpStatusCode.OK)return response;
            using(response){
                int status=(int)response.StatusCode;
                var location=response.Headers["Location"];
                if(status<300||status>=400||String.IsNullOrEmpty(location))break;
                url=new Uri(url,location);
            }
        }
        throw new InvalidDataException("更新地址无效或重定向过多。");
    }
    internal static InstallerUpdate Latest(Version current){
        using(var response=Get("https://api.github.com/repos/"+Repo+"/releases/latest"))
        using(var stream=response.GetResponseStream())
        using(var data=new MemoryStream()){
            byte[] buffer=new byte[16384];int n;
            while((n=stream.Read(buffer,0,buffer.Length))>0){
                if(data.Length+n>1024*1024)throw new InvalidDataException("版本信息过大。");
                data.Write(buffer,0,n);
            }
            return Parse(Encoding.UTF8.GetString(data.ToArray()),current);
        }
    }
    internal void Download(string stage,Action<int> report){
        using(var response=Get("https://github.com/"+Repo+"/releases/download/v"+Version+"/"+AssetName))
        using(var stream=response.GetResponseStream())Save(stream,stage,report);
    }
    internal void Save(Stream input,string stage,Action<int> report){
        bool created=false;
        try{
            using(var output=new FileStream(stage,FileMode.CreateNew,FileAccess.Write,FileShare.None)){
                created=true;
                byte[] buffer=new byte[131072];int n,previous=-1;
                while((n=input.Read(buffer,0,buffer.Length))>0){
                    if(output.Length+n>size)throw new InvalidDataException("安装器大小不匹配。");
                    output.Write(buffer,0,n);
                    int percent=(int)(output.Length*100/size);
                    if(percent!=previous&&report!=null)report(percent);
                    previous=percent;
                }
                if(output.Length!=size)throw new InvalidDataException("下载不完整。");
            }
            if(!String.Equals(Setup.Hash(stage),digest,StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("安装器 SHA-256 校验失败。");
        }catch{if(created)File.Delete(stage);throw;}
    }
    const string PreviousKey="LEONIDA_INSTALLER_PREVIOUS";
    internal static void Launch(string path,string backup){
        var start=new ProcessStartInfo(path){UseShellExecute=false,WorkingDirectory=Path.GetDirectoryName(path)};
        start.EnvironmentVariables[PreviousKey]=backup.Substring(path.Length+1,32)+"|"+Setup.Hash(backup);
        using(var child=Process.Start(start)){
            if(child==null||child.WaitForExit(350)&&child.ExitCode!=0)
                throw new IOException("新版安装器启动失败。");
        }
    }
    // The old image can stay locked until the previous installer exits.
    // Accept only a verified sibling of this executable, never an arbitrary path.
    internal static void CleanPrevious(){
        var value=Environment.GetEnvironmentVariable(PreviousKey);
        if(String.IsNullOrEmpty(value))return;
        Environment.SetEnvironmentVariable(PreviousKey,null);
        if(!Regex.IsMatch(value,@"\A[0-9a-f]{32}\|[0-9a-f]{64}\z"))return;
        var path=Assembly.GetExecutingAssembly().Location+"."+value.Substring(0,32)+".bak";
        bool verified=false;
        for(int i=0;i<50;i++){
            try{
                if(!File.Exists(path)||(File.GetAttributes(path)&FileAttributes.ReparsePoint)!=0)return;
                if(!verified&&Setup.Hash(path)!=value.Substring(33))return;
                verified=true;File.Delete(path);return;
            }catch(IOException){}catch(UnauthorizedAccessException){}
            Thread.Sleep(100);
        }
    }
    internal void Replace(string path,string stage,Action<string,string> launch){
        string backup=path+"."+Guid.NewGuid().ToString("N")+".bak";
        File.Move(path,backup);
        bool placed=false;
        try{
            File.Move(stage,path);placed=true;
            using(var guard=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read)){
                if(!String.Equals(Setup.Hash(path),digest,StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("新版安装器校验失败。");
                launch(path,backup);
            }
        }catch{
            if(placed)File.Move(path,stage);
            File.Move(backup,path);
            throw;
        }

    }
}
