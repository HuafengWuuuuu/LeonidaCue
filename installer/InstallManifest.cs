using System;
using System.IO;
using System.Linq;
using System.Reflection;

internal static class InstallManifest {
    static readonly Assembly Installer=typeof(InstallManifest).Assembly;
    static readonly string[][] Entries=Read();
    internal static readonly string[] Files=Entries.Select(row=>row[1]).ToArray();
    internal static readonly int[] Payload=Indices("payload","config");
    internal static readonly int[] Removable=Indices("payload");
    internal static readonly int[] Legacy=Indices("legacy");

    static string[][] Read(){
        using(var reader=new StreamReader(Installer.GetManifestResourceStream("install-manifest")))
            return reader.ReadToEnd().Split(new[]{'\r','\n'},StringSplitOptions.RemoveEmptyEntries)
                .Where(line=>!line.StartsWith("#"))
                .Select(line=>line.Split('\t')).Where(row=>row[0]!="manual").ToArray();
    }
    static int[] Indices(params string[] kinds){
        return Enumerable.Range(0,Entries.Length).Where(i=>kinds.Contains(Entries[i][0])).ToArray();
    }
    internal static Stream Open(int index){
        int resource=Array.IndexOf(Payload,index);
        if(resource<0)throw new ArgumentOutOfRangeException("index");
        return Installer.GetManifestResourceStream("file"+resource);
    }
}
