using System;
using System.Collections.Generic;
using System.Drawing.Text;
using System.IO;

internal static partial class Setup {
    const int UserFontCount=8;

    static bool ValidFontFile(string path){
        try{
            var file=new FileInfo(path);
            if(!file.Exists||file.Length<12||file.Length>24*1024*1024)return false;
            string ext=Path.GetExtension(path);
            if(!String.Equals(ext,".ttf",StringComparison.OrdinalIgnoreCase)&&
               !String.Equals(ext,".ttc",StringComparison.OrdinalIgnoreCase))return false;
            using(var collection=new PrivateFontCollection()){
                collection.AddFontFile(path);
                return collection.Families.Length>0;
            }
        }catch(Exception){return false;}
    }

    internal static void ImportFonts(Runner runner,Dictionary<int,byte[]> data,string[] paths){
        if(paths==null||paths.Length==0)return;
        var hashes=new HashSet<string>();
        var free=new Queue<int>();
        for(int i=0;i<UserFontCount;i++){
            int index=UserFonts+i;
            var existing=Snapshot(runner.At(Files[index]));
            if(existing==null)free.Enqueue(index);else hashes.Add(existing);
        }
        foreach(var path in paths){
            if(!ValidFontFile(path))
                throw new IOException("请选择有效的 TTF 或 TTC 字体文件，每款不超过 24 MiB。 "+Path.GetFileName(path));
            byte[] bytes=File.ReadAllBytes(path);
            var digest=Digest(bytes);
            if(!hashes.Add(digest))continue;
            if(free.Count==0)throw new IOException("自定义字体已达 8 款上限。原有字体已保留。");
            data[free.Dequeue()]=bytes;
        }
    }
}
