using System;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Threading;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;

internal sealed class CatalogPackage:IDisposable {
    internal const string Bin="catalog.bin", Stamp="catalog.version";
    const string ManifestName="catalog-manifest.json";
    const int ManifestLimit=16*1024, VersionLimit=512;
    static readonly Lazy<Manifest> Embedded=new Lazy<Manifest>(ReadEmbedded);
    internal static Manifest Expected {get{return Embedded.Value;}}
    readonly string directory;
    readonly bool temporary;

    public sealed class FileMetadata {
        public long size {get;set;}
        public string sha256 {get;set;}
        internal bool Valid(long limit){
            return size>0&&size<=limit&&Regex.IsMatch(sha256??"",@"\A[0-9a-fA-F]{64}\z");
        }
        internal bool Same(FileMetadata other){
            return other!=null&&size==other.size&&String.Equals(sha256,other.sha256,StringComparison.OrdinalIgnoreCase);
        }
        internal bool Matches(string path){
            var file=new FileInfo(path);
            return file.Exists&&file.Length==size&&String.Equals(sha256,Setup.Hash(path),StringComparison.OrdinalIgnoreCase);
        }
    }
    public sealed class Manifest {
        public string schema {get;set;}
        public string language {get;set;}
        public string assetName {get;set;}
        public string profile {get;set;}
        public string packHash {get;set;}
        public FileMetadata catalog {get;set;}
        public FileMetadata versionFile {get;set;}
        public FileMetadata archive {get;set;}
        internal bool SameCatalog(Manifest other){
            return other!=null&&schema==other.schema&&language==other.language&&assetName==other.assetName&&
                profile==other.profile&&String.Equals(packHash,other.packHash,StringComparison.OrdinalIgnoreCase)&&
                catalog.Same(other.catalog)&&versionFile.Same(other.versionFile);
        }
    }
    static Manifest Parse(string json){
        return new JavaScriptSerializer().Deserialize<Manifest>(json);
    }
    static Manifest ReadEmbedded(){
        using(var stream=typeof(CatalogPackage).Assembly.GetManifestResourceStream("catalog-manifest")){
            if(stream==null)throw new InvalidDataException("安装器缺少字幕库清单。");
            var manifest=Parse(InstallerUpdate.ReadText(stream,ManifestLimit,CancellationToken.None));
            if(manifest==null||manifest.schema!="leonida.catalog.v1"||
               !Regex.IsMatch(manifest.language??"",@"\A[a-zA-Z0-9-]+\z")||
               manifest.assetName!="LeonidaCue-catalog-"+manifest.language+".zip"||
               String.IsNullOrWhiteSpace(manifest.profile)||
               !Regex.IsMatch(manifest.packHash??"",@"\A[0-9a-fA-F]{64}\z")||
               manifest.catalog==null||!manifest.catalog.Valid(1024L*1024*1024)||
               manifest.versionFile==null||!manifest.versionFile.Valid(VersionLimit))
                throw new InvalidDataException("安装器的字幕库清单无效。");
            return manifest;
        }
    }
    CatalogPackage(string directory,bool temporary=false){
        this.directory=directory;this.temporary=temporary;
    }
    static CatalogPackage CreateTemporary(){
        string directory=Path.Combine(Path.GetTempPath(),"LeonidaCue-catalog-"+Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(directory);
        return new CatalogPackage(directory,true);
    }
    string At(string name){return Path.Combine(directory,name);}
    internal string Source(int index){
        return At(InstallManifest.LogicalIndex(index)==InstallManifest.CatalogFile?Bin:Stamp);
    }
    internal static FileMetadata Metadata(int index){
        return InstallManifest.LogicalIndex(index)==InstallManifest.CatalogFile?Expected.catalog:Expected.versionFile;
    }
    public void Dispose(){
        if(!temporary)return;
        foreach(var name in new[]{Bin,Stamp,Expected.assetName})Setup.Cleanup(()=>File.Delete(At(name)));
        Setup.Cleanup(()=>Directory.Delete(directory));
    }
    internal static string FindReady(Runner runner,bool package,bool disabled){
        string flat=Path.GetDirectoryName(runner.FileAt(InstallManifest.CatalogFile));
        if(package){
            int index=InstallManifest.PackageIndex(InstallManifest.CatalogFile);
            string target=Path.GetDirectoryName(runner.FileAt(index,disabled));
            if(ReadyAt(target))return target;
        }
        return ReadyAt(flat)?flat:null;
    }
    static bool ReadyAt(string directory){
        string bin=Path.Combine(directory,Bin),stamp=Path.Combine(directory,Stamp);
        Setup.Safe(bin);Setup.Safe(stamp);
        return File.Exists(stamp)&&Expected.versionFile.Matches(stamp)&&Expected.catalog.Matches(bin);
    }
    static void CheckStamp(string path,Manifest expected){
        if(!File.Exists(path))throw new InvalidDataException("缺少 catalog.version，请将它与 catalog.bin 放在同一目录。");
        using(var stamp=File.OpenRead(path)){
            if(stamp.Length>VersionLimit)throw new InvalidDataException("字幕库版本不匹配（catalog.version 无效）。");
            string text=InstallerUpdate.ReadText(stamp,VersionLimit,CancellationToken.None);
            string[] fields=text.Split((char[])null,StringSplitOptions.RemoveEmptyEntries);
            if(fields.Length!=3||fields[0]!=expected.profile||
               !String.Equals(fields[1],expected.packHash,StringComparison.OrdinalIgnoreCase)||
               !String.Equals(fields[2],expected.catalog.sha256,StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("字幕库版本不匹配，请选择与此安装器对应的字幕库。");
        }
    }
    internal static CatalogPackage Import(string path){
        if(String.Equals(Path.GetFileName(path),Bin,StringComparison.OrdinalIgnoreCase)){
            var source=new CatalogPackage(Path.GetDirectoryName(Path.GetFullPath(path)));
            CheckStamp(source.At(Stamp),Expected);
            if(!Expected.versionFile.Matches(source.At(Stamp))||!Expected.catalog.Matches(source.At(Bin)))
                throw new InvalidDataException("字幕库大小或 SHA-256 校验失败。");
            return source;
        }
        if(!String.Equals(Path.GetExtension(path),".zip",StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("请选择字幕库 ZIP 或 catalog.bin。");
        var extracted=CreateTemporary();
        try{
            extracted.Extract(path,CancellationToken.None);
            return extracted;
        }catch{extracted.Dispose();throw;}
    }
    void Extract(string path,CancellationToken cancel){
        using(var input=File.OpenRead(path))
        using(var archive=new ZipArchive(input,ZipArchiveMode.Read)){
            var entries=archive.Entries.ToArray();
            if(!entries.Any(e=>e.FullName==Stamp))throw new InvalidDataException("字幕库 ZIP 缺少 catalog.version。");
            if(entries.Length!=3||entries.Select(e=>e.FullName).Distinct().Count()!=3||
               !entries.Any(e=>e.FullName==Bin)||!entries.Any(e=>e.FullName==ManifestName))
                throw new InvalidDataException("字幕库 ZIP 文件不完整或布局无效。");
            using(var stream=archive.GetEntry(ManifestName).Open()){
                var contents=Parse(InstallerUpdate.ReadText(stream,ManifestLimit,cancel));
                if(!Expected.SameCatalog(contents))
                    throw new InvalidDataException("字幕库清单与安装器不匹配，请选择对应版本。");
            }
            ExtractFile(archive.GetEntry(Stamp),Expected.versionFile,cancel);
            CheckStamp(At(Stamp),Expected);
            ExtractFile(archive.GetEntry(Bin),Expected.catalog,cancel);
        }
    }
    void ExtractFile(ZipArchiveEntry entry,FileMetadata expected,CancellationToken cancel){
        if(entry.Length!=expected.size)throw new InvalidDataException(entry.Name+" 大小不匹配。");
        using(var stream=entry.Open())
            InstallerUpdate.SaveFile(stream,At(entry.Name),expected.size,expected.sha256,entry.Name,null,cancel);
    }
    internal static bool ReleaseMatches(Manifest expected,string json,InstallerUpdate.Asset asset){
        if(asset==null||asset.name!=expected.assetName||asset.size<=0||
           asset.size>expected.catalog.size+1024*1024||
           !Regex.IsMatch(asset.digest??"",@"\Asha256:[a-fA-F0-9]{64}\z"))return false;
        try{
            var released=Parse(json);
            return expected.SameCatalog(released)&&released.archive!=null&&
                released.archive.Same(new FileMetadata{size=asset.size,sha256=asset.digest.Substring(7)});
        }catch(ArgumentException){return false;}
         catch(InvalidOperationException){return false;}
    }
    internal sealed class ReleaseArchive {
        internal Version Version;
        internal InstallerUpdate.Asset Asset;
    }
    static ReleaseArchive FindMatch(Manifest expected,InstallerUpdate.Release release,Func<Version,string> manifestFor){
        Version version=InstallerUpdate.StableVersion(release);
        if(version==null)return null;
        var assets=(release.assets??new InstallerUpdate.Asset[0]).Where(asset=>asset!=null).ToArray();
        var archives=assets.Where(asset=>asset.name==expected.assetName).ToArray();
        if(archives.Length!=1||assets.Count(asset=>asset.name==ManifestName&&asset.size>0&&asset.size<=ManifestLimit)!=1)
            return null;
        var archive=archives[0];
        string manifest=manifestFor(version);
        return manifest!=null&&ReleaseMatches(expected,manifest,archive)
            ?new ReleaseArchive{Version=version,Asset=archive}:null;
    }
    internal static ReleaseArchive FindRelease(Manifest expected,Version current,
                                                Func<string,bool,string> releaseJson,Func<Version,string> manifestFor){
        var json=new JavaScriptSerializer{MaxJsonLength=1024*1024};
        string tagged=releaseJson("/tags/v"+current,true);
        var match=tagged==null?null:FindMatch(expected,json.Deserialize<InstallerUpdate.Release>(tagged),manifestFor);
        if(match!=null)return match;
        for(int page=1;;page++){
            var releases=json.Deserialize<InstallerUpdate.Release[]>(
                releaseJson("?per_page=20&page="+page,false));
            if(releases==null||releases.Length==0)break;
            foreach(var release in releases){
                if(release!=null&&release.tag_name=="v"+current)continue;
                match=FindMatch(expected,release,manifestFor);
                if(match!=null)return match;
            }
        }
        throw new InvalidDataException("正式版发布中没有找到匹配此安装器的字幕库。");
    }
    internal static CatalogPackage Download(Action<int> report,CancellationToken cancel){
        try{
            if(report!=null)report(0);
            var release=FindRelease(Expected,InstallerUpdate.Current(),
                (suffix,missing)=>InstallerUpdate.ReleaseJson(suffix,cancel,missing),
                version=>InstallerUpdate.Get(InstallerUpdate.AssetUrl(version,ManifestName),cancel,
                    stream=>InstallerUpdate.ReadText(stream,ManifestLimit,cancel),true));
            var downloaded=CreateTemporary();
            try{
                string path=downloaded.At(Expected.assetName);
                InstallerUpdate.Get(InstallerUpdate.AssetUrl(release.Version,release.Asset.name),cancel,stream=>{
                    InstallerUpdate.SaveFile(stream,path,release.Asset.size,release.Asset.digest.Substring(7),"字幕库 ZIP",report,cancel);
                    return true;
                });
                downloaded.Extract(path,cancel);
                File.Delete(path);
                return downloaded;
            }catch{downloaded.Dispose();throw;}
        }catch(OperationCanceledException){throw;}
         catch(Exception e){
            throw new IOException("字幕库下载失败，请重试，或点击“本地包…”选择手动下载的字幕库。CLI 可使用 --catalog。\n"+e.Message,e);
        }
    }
    internal static CatalogPackage Acquire(Runner runner,string path,Action<int> report,CancellationToken cancel){
        bool package=runner.SupportsPackages(),disabled=runner.PackageDisabled();
        string ready=FindReady(runner,package,disabled);
        if(ready!=null)return new CatalogPackage(ready);
        return path!=null?Import(path):Download(report,cancel);
    }
}
