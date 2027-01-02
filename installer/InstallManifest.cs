using System;
using System.IO;
using System.Linq;
using System.Reflection;

internal static class InstallManifest {
    internal const string PackageRoot="packages/leonidacue", DisabledRoot="packages/.disabled/leonidacue";
    static readonly Assembly Installer=typeof(InstallManifest).Assembly;
    static readonly string[][] Entries=Read();
    internal static readonly string[] Files=Entries.Select(row=>row[1]).ToArray();
    internal static readonly int PackageManifest=Array.IndexOf(Files,PackageRoot+"/vise.mod.json");
    internal static readonly int CatalogFile=Array.IndexOf(Files,"plugins/LeonidaCue/catalog.bin");
    internal static readonly int CatalogVersion=Array.IndexOf(Files,"plugins/LeonidaCue/catalog.version");
    static readonly int[] ResourceSlots=Indices("payload","config","package-payload");
    internal static readonly int[] Packaged=Indices("package","package-payload");
    internal static readonly int[] Legacy=Indices("legacy");
    internal static readonly int[] Flat=Enumerable.Range(0,Entries.Length).Except(Packaged).ToArray();
    static readonly int[] Aliases=Entries.Select(row=>row[0]=="package"?Array.IndexOf(Files,row[2]):-1).ToArray();

    internal static int PackageIndex(int flat){return Array.IndexOf(Aliases,flat);}
    internal static int LogicalIndex(int index){return Aliases[index]<0?index:Aliases[index];}
    internal static bool IsPackaged(int index){return Files[index].StartsWith(PackageRoot+"/",StringComparison.Ordinal);}
    internal static string PathFor(int index,bool disabled){
        return disabled&&IsPackaged(index)?DisabledRoot+Files[index].Substring(PackageRoot.Length):Files[index];
    }
    internal static string Kind(int index){
        var kind=Entries[LogicalIndex(index)][0];
        return kind=="package-payload"?"payload":kind;
    }
    internal static bool IsResource(int index){
        string kind=Kind(index);
        return kind=="payload"||kind=="config";
    }
    internal static bool IsCatalog(int index){
        int logical=LogicalIndex(index);
        return logical==CatalogFile||logical==CatalogVersion;
    }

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
        int resource=Array.IndexOf(ResourceSlots,LogicalIndex(index));
        if(resource<0)throw new ArgumentOutOfRangeException("index");
        return Installer.GetManifestResourceStream("file"+resource);
    }
}
