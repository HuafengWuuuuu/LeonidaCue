// Windows x64, .NET Framework 4.8. All inputs and output stay on this machine.
using System;
using System.IO;
using System.IO.Compression;
using System.Text;
using System.Collections.Generic;
using System.Security.Cryptography;
using System.Runtime.InteropServices;

internal sealed partial class Catalog {
    static void Check(bool ok,string why) { if(!ok) throw new InvalidDataException(why); }
    static string Hex(byte[] bytes) {return BitConverter.ToString(bytes).Replace("-","").ToLowerInvariant();}
    static string Digest(Stream s) {using(var h=SHA256.Create())return Hex(h.ComputeHash(s));}
    static string Digest(string path) {using(var f=File.OpenRead(path))return Digest(f);}
    static void Log(string msg) {
        Console.WriteLine(msg);
    }
    static void Commit(string src,string dest) {
        if(File.Exists(dest))File.Replace(src,dest,null);else File.Move(src,dest);
    }
    static int Main(string[] args) {
        root=AppDomain.CurrentDomain.BaseDirectory;
        try {
            using(var gate=new FileStream(Path.Combine(root,"catalog.lock"),FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.None,1,FileOptions.DeleteOnClose))
                return Prepare(args.Length==1 ? args[0] : null);
        } catch(Exception e) {
            try {Log("Initialization failed: "+e.Message);} catch {}
            return 10;
        }
    }
    static int Prepare(string title) {
        string zip=Path.Combine(root,"pack.zh-Hans.zip"),dest=Path.Combine(root,"catalog.bin");
        string stamp=Path.Combine(root,"catalog.version");
        bool valid=false;
        if(File.Exists(dest)) {
            var hash=Digest(dest);
            valid=File.Exists(stamp) && File.ReadAllText(stamp)==Profile+" "+PackHash+" "+hash;
        }
        if(!File.Exists(zip))return valid?2:3;
        try {
            using(var file=File.OpenRead(zip)) {
                if(Digest(file)!=PackHash){Log("Unsupported or damaged pack. Expected v1.5.0 Simplified Chinese.");return valid?4:5;}
                if(valid)return 0;
                string game;
                int result=LocateGame(title,out game);
                if(result!=0)return result;
                string archive=Path.Combine(game,"audio.rpf");
                if(new FileInfo(archive).Length!=AudioSize ||
                   Digest(Path.Combine(game,TitleName))!=GameHash){
                    Log("Unsupported game files. Expected 1.0.2.1.");
                    return 8;
                }
                string work=Path.Combine(root,"build-"+Guid.NewGuid().ToString("N"));
                Directory.CreateDirectory(work);
                try {
                    file.Position=0;
                    string tmp=Path.Combine(work,"catalog.bin"),v=Path.Combine(work,"version");
                    using(var z=new ZipArchive(file,ZipArchiveMode.Read))
                        new Catalog().Build(z,archive,work,tmp);
                    File.WriteAllText(v,Profile+" "+PackHash+" "+Digest(tmp),Utf8);
                    Commit(tmp,dest);
                    Commit(v,stamp);
                    Log("Local catalog ready.");
                    return 0;
                } finally { CleanWork(work); }
            }
        } catch(Exception e) { Log(e.Message);return valid?4:10; }
    }

    static void CleanWork(string work) {
        string[] files;
        try { files=Directory.GetFiles(work); }
        catch(IOException) { files=new string[0]; }
        catch(UnauthorizedAccessException) { files=new string[0]; }
        foreach(string file in files) {
            try { File.Delete(file); }
            catch(IOException) {}
            catch(UnauthorizedAccessException) {}
        }
        try { Directory.Delete(work); }
        catch(IOException) {}
        catch(UnauthorizedAccessException) {}
    }

    // Read only the verified release databases. No provider installation required.
    [DllImport("winsqlite3.dll",CallingConvention=CallingConvention.Cdecl)]
    static extern int sqlite3_open_v2(byte[] path,out IntPtr db,int flags,IntPtr vfs);
    [DllImport("winsqlite3.dll",CallingConvention=CallingConvention.Cdecl)]
    static extern int sqlite3_prepare_v2(IntPtr db,byte[] sql,int len,out IntPtr stmt,IntPtr tail);
    [DllImport("winsqlite3.dll",CallingConvention=CallingConvention.Cdecl)]
    static extern int sqlite3_step(IntPtr stmt);
    [DllImport("winsqlite3.dll",CallingConvention=CallingConvention.Cdecl)]
    static extern IntPtr sqlite3_column_text16(IntPtr stmt,int column);
    [DllImport("winsqlite3.dll",CallingConvention=CallingConvention.Cdecl)]
    static extern double sqlite3_column_double(IntPtr stmt,int column);
    [DllImport("winsqlite3.dll",CallingConvention=CallingConvention.Cdecl)]
    static extern int sqlite3_finalize(IntPtr stmt);
    [DllImport("winsqlite3.dll",CallingConvention=CallingConvention.Cdecl)]
    static extern int sqlite3_close(IntPtr db);
    static string Text(IntPtr stmt,int n) {return Marshal.PtrToStringUni(sqlite3_column_text16(stmt,n))??"";}

    class Span {public int first,count,kind; public long bank; public uint wave;}
    readonly Dictionary<string,Span>[] ids=new Dictionary<string,Span>[4];
    readonly SortedSet<long> banks=new SortedSet<long>();
    readonly List<byte[]> links=new List<byte[]>(1157000);
    int total;
    static uint Wave(string s){return Convert.ToUInt32(s,16);}
    static string Role(int kind,Span span,string speaker,string text) {
        if(kind==1)return "路人";
        if(kind==2)return Station(span.bank);
        if(kind==3)return text.StartsWith("纯音乐",StringComparison.Ordinal)?"instrumental":"";
        switch(speaker) {
            case "Central/heli dispatch":return "调度中心";
            case "air_unit":return "机组警员";
            case "military":return "军方";
            case "":case "警务无线电":return "警用无线电";
            default:return speaker;
        }
    }
    // Keep the Chinese pool and cue lengths unchanged for older readers.
    static string Normalize(string value) {
        return String.Join(" ",value.Split((char[])null,StringSplitOptions.RemoveEmptyEntries));
    }
    void ReadLines(int k,string file,BinaryWriter rows,BinaryWriter pool,BinaryWriter originals,BinaryWriter offsets) {
        IntPtr db=IntPtr.Zero,stmt=IntPtr.Zero;
        ids[k]=new Dictionary<string,Span>(k==0?1120000:4096,StringComparer.Ordinal);
        try {
            Check(sqlite3_open_v2(Utf8.GetBytes(file+"\0"),out db,1,IntPtr.Zero)==0,"Cannot open subtitle database");
            const string sql="SELECT audio_id,a,b,zh,speaker,src FROM subtitle_cue ORDER BY audio_id,a,b,zh";
            Check(sqlite3_prepare_v2(db,Utf8.GetBytes(sql+"\0"),-1,out stmt,IntPtr.Zero)==0,"Unknown subtitle schema");
            int rc;
            while((rc=sqlite3_step(stmt))==100) {
                string text=Text(stmt,3).Trim();
                if(text.Length==0)continue;
                uint start=checked((uint)Math.Round(sqlite3_column_double(stmt,1)*1000));
                uint end=checked((uint)Math.Round(sqlite3_column_double(stmt,2)*1000));
                if(end<=start)continue;
                string id=Text(stmt,0);
                Span span;
                if(!ids[k].TryGetValue(id,out span)) {
                    span=new Span { first=total,kind=k };
                    if(k<3 && !id.StartsWith("audio_snapmatic_",StringComparison.Ordinal)) {
                        string[] parts=id.Split('_');
                        span.bank=Convert.ToInt64(parts[1],16);
                        span.wave=Wave(k==2?parts[parts.Length-1]:parts[2]);
                        if(k<2||parts.Length==3)banks.Add(span.bank);
                    }
                    ids[k].Add(id,span);
                }
                string role=Role(k,span,Text(stmt,4),text);
                byte[] data=Utf8.GetBytes(id+"\0"+role+"\0"+text);
                rows.Write(start);rows.Write(end);rows.Write(checked((uint)pool.BaseStream.Position));rows.Write(data.Length);
                pool.Write(data);
                string source=Normalize(Text(stmt,5));
                if(source.Length>0 && source.IndexOf('\0')<0 && source!=Normalize(text)) {
                    byte[] raw=Utf8.GetBytes(source);
                    if(raw.Length<=4096)originals.Write(raw);
                }
                offsets.Write(checked((uint)originals.BaseStream.Position));
                span.count++;total++;
            }
            Check(rc==101,"Cannot read subtitle rows");
        } finally {
            if(stmt!=IntPtr.Zero)sqlite3_finalize(stmt);
            if(db!=IntPtr.Zero)sqlite3_close(db);
        }
    }
    void Build(ZipArchive zip,string archive,string work,string output,Action<string> progress=null) {
        string[] names={"police_unified","npc","radio","music"};
        string[] labels={"警务语音","路人对话","电台节目","歌曲歌词"};
        string rowsFile=Path.Combine(work,"cues"),poolFile=Path.Combine(work,"text");
        string sourceFile=Path.Combine(work,"originals"),offsetFile=Path.Combine(work,"offsets");
        using(var originals=new BinaryWriter(File.Create(sourceFile)))
        using(var offsets=new BinaryWriter(File.Create(offsetFile)))
        using(var rows=new BinaryWriter(File.Create(rowsFile)))
        using(var pool=new BinaryWriter(File.Create(poolFile))) {
            offsets.Write(0u);
            for(int k=0;k<4;k++) {
                if(progress!=null)progress("正在整理"+labels[k]+"  ·  "+(k+1)+" / 6");
                string db=Path.Combine(work,"part.sqlite");
                using(var src=zip.GetEntry("zh-Hans/"+names[k]+".sqlite").Open())
                using(var dst=File.Create(db))src.CopyTo(dst);
                ReadLines(k,db,rows,pool,originals,offsets);File.Delete(db);
                Log(names[k]+" assets "+ids[k].Count+" cumulative cues "+total);
            }
        }
        Check(total==1266723,"Unexpected cue count");
        if(progress!=null)progress("正在关联游戏音频与台词  ·  5 / 6");
        Bind(archive);
        if(progress!=null)progress("正在生成并校验字幕映射表  ·  6 / 6");
        links.Sort(delegate(byte[] x,byte[] y) {
            for(int i=0;i<80;i++)if(x[i]!=y[i])return x[i]-y[i];
            return 0;
        });
        using(var w=new BinaryWriter(File.Create(output))) {
            w.Write(Utf8.GetBytes("LC080v1\0"));w.Write(links.Count);w.Write(total);
            foreach(var row in links)w.Write(row);
            // Original text, N+1 relative offsets, byte length, N, magic.
            Check(new FileInfo(offsetFile).Length==4L*(total+1),"Unexpected original index size");
            foreach(var f in new[]{rowsFile,poolFile,sourceFile,offsetFile})using(var src=File.OpenRead(f))src.CopyTo(w.BaseStream);
            w.Write(checked((uint)new FileInfo(sourceFile).Length));
            w.Write(total);w.Write(Utf8.GetBytes("LCORG02\0"));
            w.BaseStream.Flush();
        }
    }
}
