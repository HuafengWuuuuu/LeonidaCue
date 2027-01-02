using System;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Reflection;
using System.Collections.Generic;
using System.Web.Script.Serialization;
class TestUpdate {
    static void Check(bool ok){if(!ok)throw new Exception("unexpected update result");}
    static void Reject(Action task){
        try{task();}catch(InvalidDataException){return;}
        throw new Exception("unsafe update accepted");
    }
    static void CheckCancellation(InstallerUpdate update,string stage,bool sendBody){
        var listener=new TcpListener(IPAddress.Loopback,0);
        listener.Start();
        try{
            using(var cancel=new CancellationTokenSource())
            using(var reached=new ManualResetEventSlim()){
                var request=(HttpWebRequest)WebRequest.Create("http://127.0.0.1:"+((IPEndPoint)listener.LocalEndpoint).Port);
                request.Proxy=null;
                request.ReadWriteTimeout=30000;
                var task=Task.Run(()=>{
                    try{
                        InstallerUpdate.WithResponse(request,cancel.Token,response=>{
                            using(var body=response.GetResponseStream())
                                update.Save(body,stage,p=>reached.Set(),cancel.Token);
                            return true;
                        });
                        return false;
                    }catch(OperationCanceledException){return true;}
                });
                using(var socket=listener.AcceptTcpClient())
                using(var stream=socket.GetStream()){
                    socket.ReceiveTimeout=5000;
                    int size=0,newlines=0;
                    while(newlines<2&&size++<8192){
                        int b=stream.ReadByte();
                        if(b<0)throw new IOException("missing HTTP request");
                        if(b=='\n')newlines++;
                        else if(b!='\r')newlines=0;
                    }
                    if(sendBody){
                        byte[] header=Encoding.ASCII.GetBytes("HTTP/1.1 200 OK\r\nContent-Length: 3\r\n\r\nn");
                        stream.Write(header,0,header.Length);
                        Check(reached.Wait(5000));
                    }
                    cancel.Cancel();
                    if(!task.Wait(3000)||!task.Result||File.Exists(stage))
                        throw new Exception(sendBody?"stalled response body was not canceled":"response wait was not canceled");
                }
            }
        }finally{listener.Stop();}
    }

    static void CheckCatalogRelease(string stage){
        byte[] archive=new byte[300000];
        archive[0]=42;
        File.WriteAllBytes(stage,archive);
        string digest=Setup.Hash(stage);
        File.Delete(stage);
        var serializer=new JavaScriptSerializer();
        var manifest=new CatalogPackage.Manifest{
            schema="leonida.catalog.v1",language="zh-Hans",assetName="LeonidaCue-catalog-zh-Hans.zip",
            profile="test",packHash=new string('a',64),
            catalog=new CatalogPackage.FileMetadata{size=archive.Length,sha256=new string('b',64)},
            versionFile=new CatalogPackage.FileMetadata{size=99,sha256=new string('c',64)},
            archive=new CatalogPackage.FileMetadata{size=archive.Length,sha256=digest}
        };
        var assets=new[]{
            new InstallerUpdate.Asset{name=manifest.assetName,size=archive.Length,digest="sha256:"+digest},
            new InstallerUpdate.Asset{name="catalog-manifest.json",size=1024}
        };
        var current=new InstallerUpdate.Release{tag_name="v1.0.0",draft=false,prerelease=false,assets=assets};
        var preview=new InstallerUpdate.Release{tag_name="v1.3.0",draft=false,prerelease=true,assets=assets};
        var wrong=new InstallerUpdate.Release{tag_name="v1.2.0",draft=false,prerelease=false,assets=assets};
        var compatible=new InstallerUpdate.Release{tag_name="v1.1.0",draft=false,prerelease=false,assets=assets};
        string matching=serializer.Serialize(manifest);
        Func<string,bool,string> releases=(suffix,optional)=>{
            if(suffix=="/tags/v1.0.0"){Check(optional);return serializer.Serialize(current);}
            Check(!optional&&suffix=="?per_page=20&page=1");
            return serializer.Serialize(new[]{preview,wrong,compatible});
        };
        var requests=new List<string>();
        var found=CatalogPackage.FindRelease(manifest,new Version(1,0,0),releases,version=>{
            requests.Add(version.ToString());
            if(version==new Version(1,2,0))return matching.Replace(digest,new string('0',64));
            return version==new Version(1,0,0)?matching.Replace("\"profile\":\"test\"","\"profile\":\"other\""):matching;
        });
        Check(found.Version==new Version(1,1,0)&&String.Join(",",requests)=="1.0.0,1.2.0,1.1.0");
        found=CatalogPackage.FindRelease(manifest,new Version(1,0,0),(suffix,optional)=>{
            Check(optional);return serializer.Serialize(current);
        },version=>matching);
        Check(found.Version==new Version(1,0,0));
        Check(!CatalogPackage.ReleaseMatches(manifest,matching.Replace("\"size\":300000","\"size\":300001"),assets[0]));
        var progress=new List<int>();
        InstallerUpdate.SaveFile(new MemoryStream(archive),stage,found.Asset.size,digest,
                                 "字幕库 ZIP",progress.Add,CancellationToken.None);
        Check(Setup.Hash(stage)==digest&&String.Join(",",progress)=="43,87,100");
        File.Delete(stage);
        archive[0]^=1;
        Reject(()=>InstallerUpdate.SaveFile(new MemoryStream(archive),stage,found.Asset.size,digest,
                                           "字幕库 ZIP",null,CancellationToken.None));
        Check(!File.Exists(stage));
        Console.WriteLine("PASS catalog current release, formal fallback, manifest and streamed archive checks");
    }

    [STAThread]
    static int Main(string[] args){
        try{Exercise(args);return 0;}
        catch(Exception e){Console.Error.WriteLine(e.Message+" "+e.StackTrace);return 1;}
    }
    static void Exercise(string[] args){
        string path=Assembly.GetExecutingAssembly().Location;

        if(args.Length==0){
            File.WriteAllText(path+".started",InstallerUpdate.Current().ToString());
            InstallerUpdate.CleanPrevious();
            return;
        }
        using(var form=new InstallerForm()){
            var button=(System.Windows.Forms.Button)typeof(InstallerForm)
                .GetField("updateButton",BindingFlags.Instance|BindingFlags.NonPublic).GetValue(form);
            Check(button.Text=="检查更新");
            Check(button.Enabled);
            button.Text="取消下载";
            var cancel=new System.Threading.CancellationTokenSource();
            var field=typeof(InstallerForm).GetField("download",BindingFlags.Instance|BindingFlags.NonPublic);
            if(field==null)throw new Exception("missing download cancellation");
            field.SetValue(form,cancel);
            typeof(InstallerForm).GetMethod("CheckUpdate",BindingFlags.Instance|BindingFlags.NonPublic).Invoke(form,null);
            Check(cancel.IsCancellationRequested);
        }
        string hash=Setup.Hash(path);
        string json="{\"tag_name\":\"v0.10.0\",\"draft\":false,\"prerelease\":false,\"assets\":[{\"name\":\"LeonidaInstaller.exe\",\"size\":"+new FileInfo(path).Length+",\"digest\":\"sha256:"+hash+"\"}]}";
        var release=InstallerUpdate.Parse(json,new Version(0,9,99));
        Check(release.Version.ToString()=="0.10.0");
        Check(InstallerUpdate.Parse(json,new Version(0,10,0))==null);
        Check(InstallerUpdate.Parse(json,new Version(1,0,0))==null);
        Reject(()=>InstallerUpdate.Parse(json.Replace("false","true"),new Version(0,8,0)));
        Reject(()=>InstallerUpdate.Parse(json.Replace("v0.10.0","v0.10.0-beta"),new Version(0,8,0)));
        Reject(()=>InstallerUpdate.Parse(json.Replace(hash,""),new Version(0,8,0)));
        Reject(()=>InstallerUpdate.Parse(json.Replace("Installer.exe","Other.exe"),new Version(0,8,0)));
        Check(!InstallerUpdate.Allowed(new Uri("http://github.com/x")));
        Check(!InstallerUpdate.Allowed(new Uri("https://github.com.example.org/x")));
        Check(InstallerUpdate.Allowed(new Uri("https://release-assets.githubusercontent.com/x")));
        var bytes=File.ReadAllBytes(path);
        var stage=path+".stage";
        CheckCatalogRelease(stage);
        CheckCancellation(release,stage,false);
        CheckCancellation(release,stage,true);
        File.WriteAllText(stage,"existing");
        try{release.Save(new MemoryStream(bytes),stage,null);throw new Exception("replaced unrelated staging file");}
        catch(IOException){}
        Check(File.ReadAllText(stage)=="existing");File.Delete(stage);
        Reject(()=>release.Save(new MemoryStream(bytes,0,bytes.Length-1),stage,null));
        Check(!File.Exists(stage));
        bytes[1]^=1;
        Reject(()=>release.Save(new MemoryStream(bytes),stage,null));
        Check(!File.Exists(stage));
        bytes[1]^=1;
        try{
            release.Save(new MemoryStream(bytes),stage,delegate{throw new OperationCanceledException();});
            throw new Exception("ignored cancellation");
        }catch(OperationCanceledException){}
        Check(!File.Exists(stage));
        release.Save(new MemoryStream(bytes),stage,null);
        File.WriteAllText(stage,"invalidated");
        Reject(()=>release.Replace(path,stage,delegate{throw new Exception("invalid installer launched");}));
        Check(Setup.Hash(path)==hash);
        File.Delete(stage);
        release.Save(new MemoryStream(bytes),stage,null);
        try{release.Replace(path,stage,delegate{throw new InvalidOperationException();});throw new Exception("launch failure hidden");}
        catch(InvalidOperationException){}
        Check(Setup.Hash(path)==hash);
        if(File.Exists(stage))File.Delete(stage);
        release.Save(new MemoryStream(bytes),stage,null);
        release.Replace(path,stage,InstallerUpdate.Launch);
        Console.WriteLine("PASS stable releases, validation, download corruption, launch rollback and running EXE replacement");
    }
}
