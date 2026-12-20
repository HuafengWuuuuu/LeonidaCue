using System;
using System.Collections.Generic;
using System.Drawing.Text;
using System.IO;
using System.Linq;

internal static partial class Setup {
    // Query the file itself. With repeated AddMemoryFont calls GDI+ can
    // report a previous family when the pinned buffer address is reused.
    static int FontSlot(string path){
        using(var collection=new PrivateFontCollection()){
            collection.AddFontFile(path);
            var families=collection.Families;
            try{
                if(families.Length==0)throw new IOException("无法读取字体 "+Path.GetFileName(path));
                foreach(var family in families){
                    string name=family.GetName(0x409).Replace(" ","").ToLowerInvariant();
                    switch(name){
                        case "misans": case "misansregular": return MiSansFontIndex;
                        case "microsoftyahei": case "microsoftyaheiui": case "微软雅黑": return YaHeiFontIndex;
                        case "simsun": case "宋体": return SimSunFontIndex;
                        case "lxgwwenkaigblite": case "霞鹜文楷gb轻便版": return 11;
                        case "chillroundgothic": case "寒蝉圆黑体": return 13;
                    }
                }
                return -1;
            }finally{foreach(var family in families)family.Dispose();}
        }
    }
    static readonly int[] FixedFonts={MiSansFontIndex,YaHeiFontIndex,SimSunFontIndex,11,13};
    static bool ValidFace(string path,int expected){
        try{
            var file=new FileInfo(path);
            return file.Exists&&file.Length>=12&&file.Length<=24*1024*1024&&FontSlot(path)==expected;
        }catch(Exception){return false;}
    }
    internal static void ImportFonts(Runner runner,Dictionary<int,byte[]> data,string[] paths){
        if(paths.Length==0)return;
        var hashes=new HashSet<string>();
        foreach(var index in FixedFonts){
            var existing=Snapshot(runner.At(Files[index]));
            if(existing!=null&&ValidFace(runner.At(Files[index]),index))hashes.Add(existing);
        }
        var free=new Queue<int>();
        for(int i=UserFonts;i<UserFonts+8;++i){
            var hash=Snapshot(runner.At(Files[i]));
            if(hash==null)free.Enqueue(i);else hashes.Add(hash);
        }
        foreach(var path in paths){
            long length=new FileInfo(path).Length;
            if(length<12||length>24*1024*1024||
               !(String.Equals(Path.GetExtension(path),".ttf",StringComparison.OrdinalIgnoreCase)||
                 String.Equals(Path.GetExtension(path),".ttc",StringComparison.OrdinalIgnoreCase)))
                throw new IOException("请选择不超过 24 MiB 的 TTF 或 TTC 字体。");
            byte[] bytes=File.ReadAllBytes(path);
            bool ttf=bytes.Length>=4&&bytes[0]==0&&bytes[1]==1&&bytes[2]==0&&bytes[3]==0;
            bool ttc=bytes.Length>=4&&bytes[0]=='t'&&bytes[1]=='t'&&bytes[2]=='c'&&bytes[3]=='f';
            if(bytes.Length!=length||(!ttf&&!ttc))
                throw new IOException("不支持的字体文件 "+Path.GetFileName(path));
            var digest=Digest(bytes);
            if(!hashes.Add(digest))continue;
            int fixedIndex=FontSlot(path);
            if(fixedIndex>=0){
                if(!data.ContainsKey(fixedIndex))data[fixedIndex]=bytes;
                continue;
            }
            if(free.Count==0)throw new IOException("自定义字体已达 8 款上限。原有字体已保留。");
            data[free.Dequeue()]=bytes;
        }
    }
}
