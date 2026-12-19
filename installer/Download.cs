using System;
using System.IO;
using System.Net;
using System.Security.Cryptography;

internal static partial class Setup {
    internal const string PackUrl="https://github.com/liusihang/GTAVI-LocalizationPlus-Translations/releases/download/v1.2.0/pack.zh-Hans.zip";
    const long PackBytes=133281565L;
    internal static void Change(Runner runner,string pack,bool rollback,Action<string> progress=null){
        runner.Stopped();
        if(progress==null)progress=Console.WriteLine;
        string game=null;
        if(!rollback){
            game=runner.CheckHost();CheckState(runner);
            if(runner.NeedsDownload(pack)){
                string tmp=Path.Combine(Path.GetTempPath(),"LeonidaCue-"+Guid.NewGuid().ToString("N")+".zip");
                using(var output=new FileStream(tmp,FileMode.CreateNew,FileAccess.ReadWrite,FileShare.Read|FileShare.Delete,65536,FileOptions.DeleteOnClose)){
                    Download(output,progress);
                    Commit(runner,tmp,false,false,game,progress);
                }
                return;
            }
        }
        Commit(runner,pack,rollback,false,game,progress);
    }
    internal static void Uninstall(Runner runner,Action<string> progress=null){
        Commit(runner,null,false,true,null,progress??Console.WriteLine);
    }
    static void Download(FileStream output,Action<string> progress){
        if(progress==null)progress=Console.WriteLine;
        progress("正在连接上游 GitHub…");
        try{
            ServicePointManager.SecurityProtocol=SecurityProtocolType.Tls12;
            var req=(HttpWebRequest)WebRequest.Create(PackUrl);
            req.Timeout=30000;req.ReadWriteTimeout=30000;req.UserAgent="LeonidaCue-Installer";
            using(var response=req.GetResponse())
            using(var input=response.GetResponseStream()){
                if(response.ResponseUri.Scheme!="https" || (response.ContentLength>=0 && response.ContentLength!=PackBytes))
                    throw new IOException("上游文件大小或下载地址异常。");
                var buf=new byte[65536];
                int n,last=-1;
                while((n=input.Read(buf,0,buf.Length))>0){
                    if(output.Position+n>PackBytes)throw new IOException("字幕包超过预期大小。");
                    output.Write(buf,0,n);
                    int percent=(int)(output.Position*100/PackBytes);
                    if(last!=percent)progress("正在从 GitHub 下载中文字幕包   "+(last=percent)+"%");
                }
            }
            output.Flush(true);output.Position=0;
            using(var h=SHA256.Create())
                if(output.Length!=PackBytes || BitConverter.ToString(h.ComputeHash(output)).Replace("-","").ToLowerInvariant()!=Catalog.PackHash)
                    throw new IOException("字幕包不完整或校验失败。");
            progress("已通过 SHA-256 校验，正在安装…");
        }catch(Exception e){throw new IOException("下载失败，可手动选择上游 ZIP。"+e.GetBaseException().Message);}
    }
}
