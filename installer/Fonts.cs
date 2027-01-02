using System;
using System.Collections.Generic;
using System.Drawing.Text;
using System.IO;
using System.Runtime.InteropServices;

internal static partial class Setup {
    internal const int UserFontCount=8;

    internal static IEnumerable<string> CustomFontPaths(Runner runner){
        for(int i=0;i<UserFontCount;i++){
            string path=runner.InstalledFile(UserFonts+i);
            if(File.Exists(path))yield return path;
        }
    }

    internal static string CustomFontHash(string path){return Snapshot(path);}

    internal static bool IsCustomFontPath(string path){
        string ext=Path.GetExtension(path);
        return String.Equals(ext,".ttf",StringComparison.OrdinalIgnoreCase)||
               String.Equals(ext,".ttc",StringComparison.OrdinalIgnoreCase);
    }

    internal static string FontDigest(byte[] bytes){return Digest(bytes);}

    internal static byte[] ReadFont(string path){
        const int limit=24*1024*1024;
        if(path!=null)Safe(path);
        using(var input=path==null?InstallManifest.Open(27):File.OpenRead(path)){
            if(input==null)return null;
            long length=input.Length;
            if(length<12||length>limit)return null;
            var bytes=new byte[(int)length];
            int offset=0;
            while(offset<bytes.Length){
                int read=input.Read(bytes,offset,bytes.Length-offset);
                if(read==0)return null;
                offset+=read;
            }
            if(input.ReadByte()!=-1)return null;
            uint signature=((uint)bytes[0]<<24)|((uint)bytes[1]<<16)|((uint)bytes[2]<<8)|bytes[3];
            if(signature!=0x00010000&&signature!=0x4F54544F&&signature!=0x74746366&&
               signature!=0x74727565&&signature!=0x74797031)return null;
            return bytes;
        }
    }

    static bool ValidFont(byte[] bytes){
        var pin=GCHandle.Alloc(bytes,GCHandleType.Pinned);
        try{
            using(var collection=new PrivateFontCollection()){
                collection.AddMemoryFont(pin.AddrOfPinnedObject(),bytes.Length);
                var families=collection.Families;
                foreach(var family in families)family.Dispose();
                return families.Length>0;
            }
        }catch(ArgumentException){return false;}
         catch(ExternalException){return false;}
         catch(OutOfMemoryException){return false;} // GDI+ uses this for unreadable fonts.
        finally{pin.Free();}
    }

    static void ImportFonts(Runner runner,Dictionary<int,byte[]> data,string[] paths,bool package,bool disabled,
                            Dictionary<int,string> observed){
        if(paths==null||paths.Length==0)return;
        var hashes=new HashSet<string>();
        var free=new Queue<int>();
        for(int i=0;i<UserFontCount;i++){
            int index=UserFonts+i;
            if(package)index=InstallManifest.PackageIndex(index);
            string existing;
            if(data.ContainsKey(index))existing=Digest(data[index]);
            else{
                existing=Snapshot(runner.FileAt(index,disabled));
                observed[index]=existing;
            }
            if(existing==null)free.Enqueue(index);else hashes.Add(existing);
        }
        foreach(var path in paths){
            byte[] bytes=IsCustomFontPath(path)?ReadFont(path):null;
            if(bytes==null||!ValidFont(bytes))
                throw new IOException("请选择有效的 TTF 或 TTC 字体文件，每款不超过 24 MiB。 "+Path.GetFileName(path));
            var digest=Digest(bytes);
            if(!hashes.Add(digest))continue;
            if(free.Count==0)throw new IOException("自定义字体已达 8 款上限。原有字体已保留。");
            data[free.Dequeue()]=bytes;
        }
    }
}
