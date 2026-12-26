using System;
using System.IO;
using System.Reflection;
class TestUpdate {
    static void Check(bool ok){if(!ok)throw new Exception("unexpected update result");}
    static void Reject(Action task){
        try{task();}catch(InvalidDataException){return;}
        throw new Exception("unsafe update accepted");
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
