using System;
using System.IO;
using System.Reflection;
using System.Linq;
using System.Net;
using System.Diagnostics;
using System.ComponentModel;
using System.Threading;
using System.Text;
using System.Text.RegularExpressions;
using System.Security.Cryptography;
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
        using(var reader=new StreamReader(InstallManifest.Open(2))){
            var match=Regex.Match(reader.ReadToEnd(),@"e\.version\s*==\s*""(\d+\.\d+\.\d+)""");
            if(!match.Success)throw new InvalidDataException("无法识别当前安装器的版本。");
            return new Version(match.Groups[1].Value);
        }
    }
    internal static InstallerUpdate Parse(string json,Version current){
        var r=new JavaScriptSerializer().Deserialize<Release>(json);
        Version v=StableVersion(r);
        if(v==null)throw new InvalidDataException("未找到可用的正式版。");
        if(v<=current)return null;
        var files=(r.assets??new Asset[0]).Where(x=>x!=null&&x.name==AssetName).ToArray();
        if(files.Length!=1||files[0].size<=0||files[0].size>1024L*1024*1024||
           !Regex.IsMatch(files[0].digest??"",@"\Asha256:[a-fA-F0-9]{64}\z"))
            throw new InvalidDataException("发布包缺少安装器或有效的 SHA-256 校验值。");
        return new InstallerUpdate{Version=v,Notes=r.body??"",size=files[0].size,digest=files[0].digest.Substring(7)};
    }
    internal static Version StableVersion(Release release){
        Version version;
        return release!=null&&release.draft==false&&release.prerelease==false&&
            Regex.IsMatch(release.tag_name??"",@"\Av[0-9]+\.[0-9]+\.[0-9]+\z")&&
            System.Version.TryParse(release.tag_name.Substring(1),out version)&&"v"+version==release.tag_name
            ?version:null;
    }
    internal static string AssetUrl(Version version,string name){
        return "https://github.com/"+Repo+"/releases/download/v"+version+"/"+Uri.EscapeDataString(name);
    }
    internal static bool Allowed(Uri url){
        return url.IsAbsoluteUri&&url.Scheme=="https"&&url.IsDefaultPort&&url.UserInfo==""&&
            (url.Host=="api.github.com"||url.Host=="github.com"||
             url.Host=="release-assets.githubusercontent.com"||url.Host=="objects.githubusercontent.com");
    }
    internal static T WithResponse<T>(HttpWebRequest request,CancellationToken cancel,Func<HttpWebResponse,T> read,
                                      bool missingAllowed=false){
        using(cancel.Register(request.Abort)){
            try{
                cancel.ThrowIfCancellationRequested();
                using(var response=(HttpWebResponse)request.GetResponse())return read(response);
            }catch(WebException e){
                var response=e.Response as HttpWebResponse;
                bool missing=missingAllowed&&response!=null&&response.StatusCode==HttpStatusCode.NotFound;
                if(e.Response!=null)e.Response.Dispose();
                cancel.ThrowIfCancellationRequested();
                if(missing)return default(T);
                throw;
            }catch(IOException){
                cancel.ThrowIfCancellationRequested();
                throw;
            }
        }
    }
    internal static T Get<T>(string address,CancellationToken cancel,Func<Stream,T> read,
                             bool missingAllowed=false){
        var url=new Uri(address);
        ServicePointManager.SecurityProtocol|=SecurityProtocolType.Tls12;
        for(int hop=0;hop<5&&Allowed(url);hop++){
            var request=(HttpWebRequest)WebRequest.Create(url);
            request.UserAgent="LeonidaCue-Installer";
            request.AllowAutoRedirect=false;
            request.Timeout=15000;request.ReadWriteTimeout=30000;
            T result=default(T);
            bool? success=WithResponse<bool?>(request,cancel,response=>{
                if(response.StatusCode==HttpStatusCode.OK){
                    using(var stream=response.GetResponseStream())result=read(stream);
                    return true;
                }
                int status=(int)response.StatusCode;
                var location=response.Headers["Location"];
                url=status>=300&&status<400&&!String.IsNullOrEmpty(location)?new Uri(url,location):null;
                return false;
            },missingAllowed);
            if(success!=false)return result;
            if(url==null)break;
        }
        throw new InvalidDataException("更新地址无效或重定向过多。");
    }
    internal static InstallerUpdate Latest(Version current){
        return Parse(ReleaseJson("/latest",CancellationToken.None),current);
    }
    internal static string ReleaseJson(string suffix,CancellationToken cancel,bool missingAllowed=false){
        return Get("https://api.github.com/repos/"+Repo+"/releases"+suffix,cancel,
            stream=>ReadText(stream,1024*1024,cancel),missingAllowed);
    }
    internal static string ReadText(Stream stream,int limit,CancellationToken cancel){
        using(var data=new MemoryStream()){
            byte[] buffer=new byte[4096];
            while(true){
                cancel.ThrowIfCancellationRequested();
                int count=stream.Read(buffer,0,buffer.Length);
                if(count==0)break;
                if(data.Length+count>limit)throw new InvalidDataException("发布信息过大。");
                data.Write(buffer,0,count);
            }
            return Encoding.UTF8.GetString(data.ToArray());
        }
    }
    internal void Download(string stage,Action<int> report,CancellationToken cancel){
        Get(AssetUrl(Version,AssetName),cancel,stream=>{
            Save(stream,stage,report,cancel);
            return true;
        });
    }
    internal void Save(Stream input,string stage,Action<int> report,CancellationToken cancel=default(CancellationToken)){
        SaveFile(input,stage,size,digest,"安装器",report,cancel);
    }
    internal static void SaveFile(Stream input,string stage,long size,string digest,string label,
                                  Action<int> report,CancellationToken cancel){
        bool created=false;
        try{
            using(var hash=SHA256.Create())
            using(var output=new FileStream(stage,FileMode.CreateNew,FileAccess.Write,FileShare.None)){
                created=true;
                byte[] buffer=new byte[131072];int n,previous=-1;
                while(true){
                    cancel.ThrowIfCancellationRequested();
                    n=input.Read(buffer,0,buffer.Length);
                    if(n==0)break;
                    if(output.Length+n>size)throw new InvalidDataException(label+"大小不匹配。");
                    output.Write(buffer,0,n);
                    hash.TransformBlock(buffer,0,n,buffer,0);
                    int percent=(int)(output.Length*100/size);
                    if(percent!=previous&&report!=null)report(percent);
                    previous=percent;
                }
                if(output.Length!=size)throw new InvalidDataException(label+"大小不匹配，文件不完整。");
                cancel.ThrowIfCancellationRequested();
                hash.TransformFinalBlock(new byte[0],0,0);
                var actual=BitConverter.ToString(hash.Hash).Replace("-","");
                if(!String.Equals(actual,digest,StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException(label+" SHA-256 校验失败。");
            }
        }catch{if(created)Setup.Cleanup(()=>File.Delete(stage));throw;}
    }
    const string PreviousKey="LEONIDA_INSTALLER_PREVIOUS";
    const int StartupProbeMs=350;
    internal static void Launch(string path,string backup){
        var start=new ProcessStartInfo(path){UseShellExecute=false,WorkingDirectory=Path.GetDirectoryName(path)};
        start.EnvironmentVariables[PreviousKey]=backup.Substring(path.Length+1,32)+"|"+Setup.Hash(backup);
        using(var child=Process.Start(start)){
            if(child==null||child.WaitForExit(StartupProbeMs))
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
        // Keep the original available while the parent checks startup.
        Thread.Sleep(StartupProbeMs);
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
    static bool FileBusy(IOException error){
        int code=error.HResult&0xffff;
        return code==5||code==32||code==33||code==1224;
    }
    static void Retry(Action operation,bool starting){
        for(int attempt=0;;attempt++){
            bool last=attempt==3;
            try{operation();return;}
            catch(IOException e){if(last||(!starting&&!FileBusy(e)))throw;}
            catch(UnauthorizedAccessException){if(last)throw;}
            catch(Win32Exception){if(last||!starting)throw;}
            catch(InvalidOperationException){if(last||!starting)throw;}
            Thread.Sleep(150*(attempt+1));
        }
    }
    internal sealed class RecoveryRequired:IOException {
        internal RecoveryRequired(string path,string backup,Exception update,Exception recovery)
            :base("原安装器已保存在：\n"+backup+
                  "\n\n请关闭所有安装器窗口及占用文件的程序。如果以下位置已有文件，请先将它移到别处：\n"+
                  path+"\n\n再把备份复制到这个位置并使用原文件名启动。也可将备份复制到其他目录，命名为 "+
                  Path.GetFileName(path)+" 后启动。\n\n更新错误："+update.Message+
                  "\n恢复错误："+recovery.Message,recovery){}
    }
    internal void Replace(string path,string stage,Action<string,string> launch){
        string backup=path+"."+Guid.NewGuid().ToString("N")+".bak";
        Retry(()=>CheckDigest(stage),false);
        try{Retry(()=>File.Move(path,backup),false);}
        catch(IOException e){
            throw new IOException("无法移动原安装器。请关闭占用该文件的程序后重试。 "+path,e);
        }catch(UnauthorizedAccessException e){
            throw new IOException("无法移动原安装器。请关闭占用该文件的程序，或将安装器复制到可写目录后重试。 "+path,e);
        }
        bool placed=false;
        try{
            Retry(()=>File.Move(stage,path),false);placed=true;
            FileStream guard=null;
            Retry(()=>guard=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read),false);
            using(guard){
                CheckDigest(path);
                Retry(()=>launch(path,backup),true);
            }
        }catch(Exception update){
            try{
                if(placed)Retry(()=>File.Move(path,stage),false);
                Retry(()=>File.Move(backup,path),false);
            }catch(Exception recovery){throw new RecoveryRequired(path,backup,update,recovery);}
            throw;
        }
    }
    void CheckDigest(string path){
        if(!String.Equals(Setup.Hash(path),digest,StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("新版安装器校验失败。");
    }
}
