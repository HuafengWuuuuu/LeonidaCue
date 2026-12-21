using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using System.Windows.Forms;

internal static class PanelHotkey {
    internal const string Default="Equals";
    static readonly Dictionary<Keys,string> Names=new Dictionary<Keys,string>{
        {Keys.Oemplus,Default},{Keys.OemMinus,"Minus"},{Keys.Oemcomma,"Comma"},
        {Keys.OemPeriod,"Period"},{Keys.Oem1,"Semicolon"},{Keys.Oem2,"Slash"},
        {Keys.Oem3,"Backtick"},{Keys.Oem4,"LeftBracket"},{Keys.Oem5,"Backslash"},
        {Keys.Oem6,"RightBracket"},{Keys.Oem7,"Quote"},{Keys.Home,"Home"},
        {Keys.End,"End"},{Keys.PageUp,"PageUp"},{Keys.PageDown,"PageDown"},
        {Keys.Insert,"Insert"},{Keys.Delete,"Delete"},{Keys.Space,"Space"},
        {Keys.Up,"Up"},{Keys.Down,"Down"},{Keys.Left,"Left"},{Keys.Right,"Right"}
    };
    static PanelHotkey(){
        for(int i=0;i<26;i++)Names.Add(Keys.A+i,((char)('A'+i)).ToString());
        for(int i=0;i<10;i++){
            Names.Add(Keys.D0+i,i.ToString());
            Names.Add(Keys.NumPad0+i,"NumPad"+i);
        }
        for(int i=0;i<24;i++)Names.Add(Keys.F1+i,"F"+(i+1));
    }
    internal static string FromKeys(Keys keys){
        string name;
        Keys key=keys&Keys.KeyCode;
        if(!Names.TryGetValue(key,out name)||(key==Keys.F4&&(keys&Keys.Alt)!=0))return null;
        return ((keys&Keys.Control)!=0?"Ctrl+":"")+((keys&Keys.Alt)!=0?"Alt+":"")+
               ((keys&Keys.Shift)!=0?"Shift+":"")+name;
    }
    internal static string Parse(string text){
        var parts=text.Split('+');
        Keys mods=Keys.None;
        for(int i=0;i<parts.Length-1;i++){
            string s=parts[i].Trim().ToUpperInvariant();
            Keys flag=s=="CTRL"?Keys.Control:s=="ALT"?Keys.Alt:s=="SHIFT"?Keys.Shift:Keys.None;
            if(flag==Keys.None||(flag&mods)!=0)return null;
            mods|=flag;
        }
        var key=parts[parts.Length-1].Trim();
        if(key=="=")key=Default;
        foreach(var pair in Names)
            if(String.Equals(pair.Value,key,StringComparison.OrdinalIgnoreCase))return FromKeys(mods|pair.Key);
        return null;
    }
    internal static string Label(string key){return key.Replace(Default,"=");}

    // Interpret only ASCII keys. The byte-preserving encoding keeps ANSI,
    // UTF-8, unknown settings, BOMs and mixed line endings intact on update.
    static string ReadOrEdit(byte[] bytes,string replacement,out byte[] result){
        result=null;
        bool wide=bytes.Length>=2&&bytes[0]==255&&bytes[1]==254;
        int start=wide?2:bytes.Length>=3&&bytes[0]==239&&bytes[1]==187&&bytes[2]==191?3:0;
        Encoding codec=wide?new UnicodeEncoding(false,false,true):Encoding.GetEncoding(28591);
        string text=codec.GetString(bytes,start,bytes.Length-start);
        string nl=text.Contains("\r\n")?"\r\n":"\n";
        int insert=-1,from=-1,to=-1;
        bool active=false;
        for(int i=0;i<text.Length;){
            int end=text.IndexOf('\n',i);
            if(end<0)end=text.Length;
            string line=text.Substring(i,end-i);
            int next=end<text.Length?end+1:end;
            if(line.TrimStart().StartsWith("[")){
                active=line.Trim().Equals("[LeonidaCue]",StringComparison.OrdinalIgnoreCase);
                if(active&&insert<0)insert=next;
            }else if(active){
                int eq=line.IndexOf('=');
                if(eq>=0&&line.Substring(0,eq).Trim().Equals("PanelHotkey",StringComparison.OrdinalIgnoreCase)){
                    from=i+eq+1;
                    to=end-(line.EndsWith("\r")?1:0);
                    break;
                }
            }
            i=next;
        }
        string value=from<0?Default:Parse(text.Substring(from,to-from));
        if(replacement==null)return value;
        if(from>=0)text=text.Substring(0,from)+replacement+text.Substring(to);
        else{
            string section=insert<0?"[LeonidaCue]"+nl:"";
            if(insert<0)insert=text.Length;
            string prefix=insert>0&&text[insert-1]!='\n'?nl:"";
            text=text.Insert(insert,prefix+section+"PanelHotkey="+replacement+nl);
        }
        result=new byte[start+codec.GetByteCount(text)];
        Buffer.BlockCopy(bytes,0,result,0,start);
        codec.GetBytes(text,0,text.Length,result,start);
        return value;
    }
    internal static string Read(Runner runner){
        string path=runner.At(Setup.Files[4]);
        Setup.Safe(path);
        byte[] unused;
        return !File.Exists(path)?Default:ReadOrEdit(File.ReadAllBytes(path),null,out unused);
    }
    internal static byte[] Update(byte[] bytes,string key){
        string parsed=Parse(key);
        if(parsed==null)throw new ArgumentException("不支持的面板快捷键。");
        byte[] result;
        ReadOrEdit(bytes,parsed,out result);
        return result;
    }
}
