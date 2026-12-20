using System;
using System.IO;
using System.Text;

internal sealed partial class Catalog {
    // LMB stores the selected title directory in lmb.toml at the launcher root.
    // I read only [meta] game_dir, with the same tolerant string rules LMB uses,
    // so legacy game-dir.txt and VODKA resolution remain independent candidates.
    static string LmbTomlPath(string folder) {
        string file=Path.Combine(folder,"lmb.toml");
        if(!File.Exists(file))return null;
        try {
            string section="", value=null;
            foreach(string line in File.ReadLines(file,Utf8)) {
                string text=WithoutLmbComment(line).Trim();
                if(text.Length==0)continue;
                if(text[0]=='[') {
                    int close=text.IndexOf(']');
                    section=close>1 && close==text.Length-1?text.Substring(1,close-1).Trim():null;
                    continue;
                }
                int split=FindLmbEquals(text);
                if(split<0 || !String.Equals(section,"meta",StringComparison.OrdinalIgnoreCase))continue;
                string key=text.Substring(0,split).Trim();
                if(key.Length>=2 && ((key[0]=='"' && key[key.Length-1]=='"') || (key[0]=='\'' && key[key.Length-1]=='\'')))
                    key=key.Substring(1,key.Length-2);
                if(String.Equals(key,"game_dir",StringComparison.OrdinalIgnoreCase))
                    value=LmbValue(text.Substring(split+1).Trim());
            }
            return value;
        } catch(IOException){} catch(UnauthorizedAccessException){} catch(DecoderFallbackException){}
        return null;
    }

    static string WithoutLmbComment(string line) {
        bool single=false, quoted=false, escaped=false;
        for(int i=0;i<line.Length;i++) {
            char c=line[i];
            if(quoted) {
                if(escaped)escaped=false;
                else if(c=='\\')escaped=true;
                else if(c=='"')quoted=false;
            } else if(single) {
                if(c=='\'')single=false;
            } else if(c=='\'')single=true;
            else if(c=='"')quoted=true;
            else if(c=='#'||c==';')return line.Substring(0,i);
        }
        return line;
    }

    static int FindLmbEquals(string line) {
        bool single=false, quoted=false, escaped=false;
        for(int i=0;i<line.Length;i++) {
            char c=line[i];
            if(quoted) {
                if(escaped)escaped=false;
                else if(c=='\\')escaped=true;
                else if(c=='"')quoted=false;
            } else if(single) {
                if(c=='\'')single=false;
            } else if(c=='\'')single=true;
            else if(c=='"')quoted=true;
            else if(c=='=')return i;
        }
        return -1;
    }

    static string LmbValue(string raw) {
        if(raw.Length==0)return null;
        if(raw[0]=='\'') {
            if(raw.Length<2 || raw[raw.Length-1]!='\'')return null;
            return raw.Substring(1,raw.Length-2);
        }
        if(raw[0]=='"') {
            if(raw.Length<2 || raw[raw.Length-1]!='"')return null;
            var value=new StringBuilder(raw.Length);
            for(int i=1;i<raw.Length-1;i++) {
                char c=raw[i];
                if(c!='\\'){value.Append(c);continue;}
                if(i+1>=raw.Length-1){value.Append('\\');continue;}
                char escaped=raw[++i];
                if(escaped=='n')value.Append('\n');
                else if(escaped=='r')value.Append('\r');
                else if(escaped=='t')value.Append('\t');
                else if(escaped=='"' || escaped=='\\')value.Append(escaped);
                else {value.Append('\\');value.Append(escaped);}
            }
            return value.ToString();
        }
        return raw[0]=='['?null:raw;
    }
}
